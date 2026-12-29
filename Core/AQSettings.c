#include "AQSettings.h"
#include <math.h>

const AQSetting AQSettingsTable[] = {
#define AQ_SETTING(key, kind, group, label, initial, lo, hi, detail) \
    { #key, group, label, detail, AQ##kind, offsetof(AQSettings, key), initial, lo, hi },
#include "Settings.def"
#undef AQ_SETTING
};
const size_t AQSettingsCount = sizeof AQSettingsTable / sizeof *AQSettingsTable;

AQSettings AQDefaults(void) {
    return (AQSettings){
#define AQ_SETTING(key, kind, group, label, initial, lo, hi, detail) .key = initial,
#include "Settings.def"
#undef AQ_SETTING
    };
}

double AQGet(const AQSettings *s, const AQSetting *item) {
    return *(const double *)((const char *)s + item->offset);
}

static bool inBounds(const AQSetting *item, double v) {
    if (!isfinite(v) || v < item->low || v > item->high) return false;
    return (item->control == AQNumber && item->offset != offsetof(AQSettings, sprayCount) &&
            item->offset != offsetof(AQSettings, flowSamples)) || floor(v) == v;
}

bool AQSet(AQSettings *s, const AQSetting *item, double value) {
    if (!inBounds(item, value)) return false;
    *(double *)((char *)s + item->offset) = value;
    return true;
}

bool AQValid(const AQSettings *s) {
    for (size_t i = 0; i < AQSettingsCount; i++) {
        const AQSetting *d = &AQSettingsTable[i];
        if (!inBounds(d, AQGet(s, d))) return false;
    }
    return s->minMajor < s->maxMajor && s->minMinor < s->maxMinor &&
           s->flowMin < s->flowMax && s->tapMs <= s->holdMs &&
           s->tapMs <= s->stillMs && s->holdMs < s->timeoutMs;
}

bool AQVersionSupported(long major, long minor) {
    if (minor < 0) return false;
    switch (major) {
        case 16: case 17: case 18: return minor <= 7;
        case 26: return minor <= 6;
        case 27: return minor <= 3;
        default: return false;
    }
}

bool AQPress(AQShortcut *k, const AQSettings *s, bool upButton, bool down, double now) {
    uint8_t key = upButton ? 1 : 2;
    if (!down) {
        k->held &= (uint8_t)~key;
        return false;
    }
    if (s->shortcut == 0 || (k->held & key) || !isfinite(now)) return false;
    k->held |= key;
    if (key == (uint8_t)s->shortcut) {
        k->first = key;
        k->firstTime = now;
        return false;
    }
    bool fire = k->first == (uint8_t)s->shortcut && now >= k->firstTime &&
                now - k->firstTime <= s->shortcutMs;
    k->first = 0;
    return fire;
}
