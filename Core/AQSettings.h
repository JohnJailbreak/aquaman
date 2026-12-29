#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
#define AQ_SETTING(key, kind, group, label, initial, lo, hi, detail) double key;
#include "Settings.def"
#undef AQ_SETTING
} AQSettings;

typedef enum { AQToggle, AQChoice, AQNumber } AQControl;
typedef struct {
    const char *key, *group, *label, *detail;
    AQControl control;
    size_t offset;
    double initial, low, high;
} AQSetting;

extern const AQSetting AQSettingsTable[];
extern const size_t AQSettingsCount;

AQSettings AQDefaults(void);
double AQGet(const AQSettings *s, const AQSetting *item);
bool AQSet(AQSettings *s, const AQSetting *item, double value);
bool AQValid(const AQSettings *s);
bool AQVersionSupported(long major, long minor);

typedef struct { uint8_t held, first; double firstTime; } AQShortcut;
bool AQPress(AQShortcut *state, const AQSettings *s, bool upButton, bool down, double now);
