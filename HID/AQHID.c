#include "AQHID.h"
#include <math.h>

#define D(field) kIOHIDEventFieldDigitizer##field
#define M(name) kIOHIDDigitizerEvent##name
#define P(name) kIOHIDEventPhase##name

// Each output contains a whole hand, including any stationary fingers. A
// hardware report supplies the current hand itself. A timer needs all three.
AQBatch AQExtras(const AQPlan *plan, const AQTimes *times, bool nativeReport) {
    const AQExtra choices[] = {
        { &plan->cancel, times->cancel },
        { &plan->begin, times->begin },
        { nativeReport ? NULL : &plan->current, times->current }
    };
    _Static_assert(sizeof choices / sizeof *choices == AQExtraLimit, "delivery capacity");
    AQBatch batch = {0};
    for (unsigned i = 0; i < AQExtraLimit; ++i) {
        if (choices[i].frame && choices[i].frame->count)
            batch.items[batch.count++] = choices[i];
    }
    return batch;
}

// Account for what this report will spend, then keep one way to terminate
// every possible remaining hand size. A cancellation can be smaller than the
// replacement hand and must not take that smaller hand's final spare.
unsigned AQReserveMinimum(unsigned size, unsigned admitting, unsigned cancelling) {
    if (!size || size > AQ_PATHS) return 0;
    unsigned protected = size <= admitting ? 1u : 0u;
    unsigned beginAndMotion = size == admitting ? 2u : 0u;
    return protected + beginAndMotion + (unsigned)(size == cancelling);
}

// Give a deferred tap two distinct, ordered timestamps. Use at most one
// sampling interval and never cross a previous delivery, even after a timer.
bool AQSequence(const AQPlan *plan, uint64_t stamp, uint64_t last, uint64_t spacing, AQTimes *out) {
    unsigned n = (unsigned)(plan->cancel.count != 0) + (unsigned)(plan->begin.count != 0) +
                 (unsigned)(plan->current.count != 0);
    *out = (AQTimes){.last=last};
    if (!n) return true;
    if (last > UINT64_MAX - n || !stamp) return false;
    uint64_t end = stamp >= last + n ? stamp : last + n;
    uint64_t step = (end - last) / n;
    if (spacing && step > spacing) step = spacing;
    uint64_t tick = end - (n - 1) * step;
    if (plan->cancel.count) { out->cancel = tick; if (--n) tick += step; }
    if (plan->begin.count) { out->begin = tick; if (--n) tick += step; }
    if (plan->current.count) out->current = tick;
    out->last = end;
    return true;
}

bool AQVolume(const AQHID *api, AQEvent event, bool *up, bool *pressed) {
    if (!event || api->type(event) != kIOHIDEventTypeKeyboard) return false;
    intptr_t page = api->get(event, kIOHIDEventFieldKeyboardUsagePage);
    intptr_t usage = api->get(event, kIOHIDEventFieldKeyboardUsage);
    if (page == kHIDPage_Consumer) {
        if (usage != kHIDUsage_Csmr_VolumeIncrement && usage != kHIDUsage_Csmr_VolumeDecrement) return false;
        *up = usage == kHIDUsage_Csmr_VolumeIncrement;
    } else if (page == kHIDPage_KeyboardOrKeypad) {
        if (usage != kHIDUsage_KeyboardVolumeUp && usage != kHIDUsage_KeyboardVolumeDown) return false;
        *up = usage == kHIDUsage_KeyboardVolumeUp;
    } else return false;
    *pressed = api->get(event, kIOHIDEventFieldKeyboardDown) != 0;
    return true;
}

AQReadResult AQDecode(const AQHID *api, AQEvent hand, double ms, AQRaw *raw) {
    if (!hand) return AQMalformed;
    if (api->type(hand) != kIOHIDEventTypeDigitizer) return AQUnrelated;
    intptr_t type = api->get(hand, D(Type));
    if (type != kIOHIDDigitizerTransducerTypeHand && type != kIOHIDDigitizerTransducerTypeFinger)
        return AQUnrelated;
    if (!isfinite(ms) || ms < 0) return AQMalformed;
    AQEvent children[64];
    int total = api->children(hand, children, 64);
    if (total < 0 || total > 64) return AQMalformed;
    raw->hand = hand;
    AQInput *f = &raw->input;
    f->ms = ms;
    f->count = 0;
    f->cancelAll = (api->get(hand, D(EventMask)) & M(Cancel)) != 0 ||
                   (api->phase(hand) & P(Cancelled)) != 0;
    f->anyTouch = api->get(hand, D(Touch)) != 0;
    for (int i = 0; i < total; i++) {
        AQEvent ev = children[i];
        if (!ev || ev == hand) return AQMalformed;
        if (api->type(ev) != kIOHIDEventTypeDigitizer) continue;
        if (api->get(ev, D(Type)) != kIOHIDDigitizerTransducerTypeFinger) return AQUnrelated;
        if (f->count == AQ_PATHS || api->get(ev, D(Collection))) return AQMalformed;
        intptr_t idx = api->get(ev, D(Index)), identity = api->get(ev, D(Identity));
        if (idx < 0 || idx > UINT32_MAX || identity < 0 || identity > UINT32_MAX) return AQMalformed;
        uint32_t mask = (uint32_t)api->get(ev, D(EventMask));
        uint16_t phase = api->phase(ev);
        bool touching = api->get(ev, D(Touch)) != 0;
        AQPhase edge = AQMove;
        if ((mask & M(Cancel)) || (phase & P(Cancelled))) edge = AQCancel;
        else if (!touching || (phase & P(Ended))) edge = AQUp;
        else if ((mask & M(Touch)) || (phase & P(Began))) edge = AQDown;
        else if (!mask) edge = AQStationary;
        raw->child[f->count] = ev;
        AQPoint *point = &f->points[f->count++];
        *point = (AQPoint){
            .index = (uint32_t)idx, .identity = (uint32_t)identity, .mask = mask, .phase = edge,
            .x = api->getFloat(ev, D(X)), .y = api->getFloat(ev, D(Y)),
            .z = api->getFloat(ev, D(Z)), .pressure = api->getFloat(ev, D(Pressure)),
            .twist = api->getFloat(ev, D(Twist)), .major = api->getFloat(ev, D(MajorRadius)),
            .minor = api->getFloat(ev, D(MinorRadius)), .quality = api->getFloat(ev, D(Quality)),
            .density = api->getFloat(ev, D(Density)), .irregularity = api->getFloat(ev, D(Irregularity))
        };
        point->missingPosition = (edge == AQUp || edge == AQCancel) &&
            (!(mask & M(Position)) || (point->x == 0 && point->y == 0 && point->major == 0 && point->minor == 0));
        // With a partially reported hand the union of child states is authoritative.
        if (edge != AQCancel && edge != AQUp) f->anyTouch = true;
    }
    if (!f->count && !f->cancelAll &&
        (f->anyTouch || (!api->get(hand, D(Collection)) && !(api->get(hand, D(EventMask)) & M(Touch)))))
        return AQMalformed;
    return AQScreen;
}

static bool down(AQPhase p) { return p != AQUp && p != AQCancel; }

static uint16_t phaseBits(AQPhase phase) {
    switch (phase) {
        case AQDown: return P(Began);
        case AQMove: return P(Changed);
        case AQUp: return P(Ended);
        case AQCancel: return P(Cancelled);
        case AQStationary: return P(Undefined);
    }
    return P(Undefined);
}

static uint32_t maskFor(const AQPoint *p) {
    const uint32_t boundary = M(Touch) | M(Range) | M(Identity);
    const uint32_t edge = M(FromEdgeFlat) | M(FromEdgeTip) | M(FromCorner) | M(SwipePending) |
                          M(FromEdgeForcePending) | M(FromEdgeForceActive);
    switch (p->phase) {
        case AQDown: return boundary | M(Position) | M(Attribute) | (p->mask & (edge | M(Start)));
        case AQUp: return boundary | (p->mask & (M(Position) | M(Attribute)));
        case AQCancel: return boundary | M(Cancel);
        case AQStationary: return 0;
        case AQMove: return (p->mask & ~(boundary | M(Cancel) | M(Start))) | M(Position);
    }
    return 0;
}

static uint32_t setContact(const AQHID *api, AQEvent ev, const AQPoint *p, bool synthetic) {
    uint32_t mask = maskFor(p);
    bool active = down(p->phase);
    if (synthetic) {
        api->set(ev, D(Index), p->index);
        api->set(ev, D(IsDisplayIntegrated), 1);
        api->setFloat(ev, D(Z), p->z);
        api->setFloat(ev, D(Twist), p->twist);
        api->setFloat(ev, D(MajorRadius), p->major);
        api->setFloat(ev, D(MinorRadius), p->minor);
        api->setFloat(ev, D(Quality), p->quality);
        api->setFloat(ev, D(Density), p->density);
        api->setFloat(ev, D(Irregularity), p->irregularity);
    }
    api->set(ev, D(Identity), p->identity);
    if (synthetic || p->missingPosition) {
        api->setFloat(ev, D(X), p->x);
        api->setFloat(ev, D(Y), p->y);
    }
    if (synthetic || !active) api->setFloat(ev, D(Pressure), active ? p->pressure : 0);
    api->set(ev, D(EventMask), mask);
    api->set(ev, D(Touch), active);
    api->set(ev, D(Range), active);
    api->setPhase(ev, phaseBits(p->phase));
    return mask;
}

static void setHand(const AQHID *api, AQEvent hand, const AQOutput *out, uint32_t children) {
    bool was = out->before != 0, active = out->after != 0;
    uint32_t mask = children & ~(uint32_t)(M(Touch) | M(Range) | M(Identity) | M(Cancel) | M(Start));
    uint16_t phase = P(Changed);
    if (was != active) {
        mask |= M(Touch) | M(Range) | M(Identity);
        phase = active ? P(Began) : P(Ended);
    }
    if (!active && (children & M(Cancel))) {
        mask |= M(Cancel);
        phase = P(Cancelled);
    }
    // Never carry an invisible child's location or edge metadata into the hand.
    double x = 0, y = 0;
    unsigned n = 0;
    for (unsigned i = 0; i < out->count; i++) {
        const AQPoint *p = &out->points[i];
        if (active && !down(p->phase)) continue;
        x += p->x; y += p->y; ++n;
    }
    if (!n) { x = out->points[0].x; y = out->points[0].y; n = 1; }
    api->setFloat(hand, D(X), x / n);
    api->setFloat(hand, D(Y), y / n);
    api->set(hand, D(Collection), 1);
    api->set(hand, D(Touch), active);
    api->set(hand, D(Range), active);
    api->set(hand, D(IsDisplayIntegrated), 1);
    api->set(hand, D(ChildEventMask), children);
    api->set(hand, D(EventMask), mask);
    api->setPhase(hand, phase);
}

bool AQPopulate(const AQHID *api, const AQShell *shell, const AQOutput *out,
                uint64_t sender, uint64_t timestamp) {
    if (!shell || !shell->hand || !out->count || out->count > AQ_PATHS ||
        shell->count != out->count) return false;
    uint32_t children = 0;
    for (unsigned i = 0; i < out->count; i++) {
        AQEvent ev = shell->child[i];
        if (!ev) return false;
        api->setTime(ev, timestamp);
        api->setSenderID(ev, sender);
        children |= setContact(api, ev, &out->points[i], true);
    }
    api->setTime(shell->hand, timestamp);
    api->setSenderID(shell->hand, sender);
    setHand(api, shell->hand, out, children);
    return true;
}

bool AQRewrite(const AQHID *api, const AQRaw *raw, const AQOutput *out) {
    if (!raw || !raw->hand || !out->count || out->count > raw->input.count ||
        raw->input.count > AQ_PATHS) return false;
    const AQPoint *keep[AQ_PATHS] = {0};
    for (unsigned j = 0; j < out->count; ++j) {
        unsigned i = 0;
        while (i < raw->input.count && raw->input.points[i].index != out->points[j].index) ++i;
        if (i == raw->input.count || keep[i] || !raw->child[i]) return false;
        keep[i] = &out->points[j];
    }
    // Mutate only after the whole mapping succeeded. Removing a child invalidates
    // the borrowed array, so the decode step saved the individual references.
    uint32_t children = 0;
    for (unsigned i = raw->input.count; i > 0; --i) {
        unsigned k = i - 1;
        if (!keep[k]) api->remove(raw->hand, raw->child[k], 0);
        else children |= setContact(api, raw->child[k], keep[k], false);
    }
    setHand(api, raw->hand, out, children);
    return true;
}
