#include "AQDisplay.h"
#include <math.h>

void AQSampleDisplay(const AQEngine *engine, double since, double now, AQDisplay *out) {
    *out = (AQDisplay){0};
    if (engine->settings.enabled == 0 || engine->settings.overlay == 0 || engine->recording || engine->bypass ||
        !isfinite(since) || !isfinite(now) || since < 0 || now < since) return;
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        const AQTrack *t = &engine->tracks[i];
        if (!t->tracked || t->label != AQNormal || t->started < since || t->updated > now ||
            (t->rules & (AQModeChange | AQTimeout))) continue;
        AQColor color;
        if (t->state == AQVisible) color = AQGreen;
        else if (t->state == AQHidden) color = AQRed;
        else if (t->state == AQFree && t->logged && now - t->updated <= AQ_DISPLAY_HOLD_MS &&
                 (t->last.phase == AQUp || t->last.phase == AQCancel)) {
            // AQProcess retains the last physical and last delivered point until
            // reuse. A passing quick tap already emitted both its down and up.
            color = !t->cancelled && t->shown.phase == AQUp ? AQGreen : AQRed;
        } else continue; // Stock and undecided paths have no display verdict.
        out->dots[i] = (AQDot){t->last.x, t->last.y, color};
    }
}

// Each 64-bit state holds two 21-bit points and 22 bits of their request time.
// The header is published last, with the full uptime and a nonempty-pair mask.
enum { XMax = 511, YMax = 1023, DotBits = 21, PairBits = 42 };
_Static_assert(AQ_PATHS == 12 && AQDisplayPairs == 6, "review the display transport layout");

static uint64_t quantize(double x, unsigned max) {
    return (uint64_t)(fmin(1, fmax(0, x)) * max + 0.5);
}

AQDisplayFrame AQPackDisplay(const AQDisplay *display, uint64_t requestMS) {
    AQDisplayFrame frame = {0};
    if (!requestMS || requestMS > (UINT64_MAX >> AQDisplayPairs)) return frame;
    frame.header = requestMS << AQDisplayPairs;
    for (unsigned i = 0; i < AQ_PATHS; i++) {
        AQDot d = display->dots[i];
        if ((d.color != AQGreen && d.color != AQRed) || !isfinite(d.x) || !isfinite(d.y)) continue;
        uint64_t dot = quantize(d.x,XMax) | (quantize(d.y,YMax) << 9) | ((uint64_t)d.color << 19);
        frame.header |= UINT64_C(1) << (i / 2);
        frame.pairs[i / 2] |= (requestMS << PairBits) | (dot << (DotBits * (i % 2)));
    }
    return frame;
}

bool AQUnpackDisplay(const AQDisplayFrame *frame, uint64_t since, uint64_t now, AQDisplay *out) {
    *out = (AQDisplay){0};
    uint64_t stamp = frame->header >> AQDisplayPairs;
    if (!stamp || stamp < since || stamp > now || now - stamp > AQDisplayFreshMS) return false;
    AQDisplay decoded = {0};
    for (unsigned i = 0; i < AQDisplayPairs; ++i) {
        uint64_t pair = frame->pairs[i];
        if (!(frame->header & (UINT64_C(1) << i))) {
            if (pair) return false;
            continue;
        }
        if (((pair ^ (stamp << PairBits)) >> PairBits) != 0) return false;
        uint64_t mask = (UINT64_C(1) << DotBits) - 1;
        if (!(pair & ((UINT64_C(1) << PairBits) - 1))) return false;
        for (unsigned j = 0; j < 2; ++j) {
            uint64_t dot = (pair >> (DotBits * j)) & mask;
            if (!dot) continue;
            uint64_t color = dot >> 19;
            if (color != AQGreen && color != AQRed) return false;
            decoded.dots[2*i+j] = (AQDot){
                (double)(dot & XMax) / (double)XMax, (double)((dot >> 9) & YMax) / (double)YMax, (AQColor)color
            };
        }
    }
    *out = decoded;
    return true;
}
