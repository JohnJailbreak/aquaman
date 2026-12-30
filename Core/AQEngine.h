#pragma once
#include "AQSettings.h"

#define AQ_PATHS 12
#define AQ_SPOTS 24
#define AQ_CAPTURE_MS 15000.0
#define AQ_NO_READING (-1.0)

typedef enum { AQDown = 1, AQMove, AQUp, AQCancel, AQStationary } AQPhase;
typedef enum { AQNormal, AQWater, AQFinger } AQLabel;
typedef enum { AQFree, AQStock, AQPending, AQVisible, AQHidden } AQState;
typedef enum { AQRejected, AQAccepted, AQCancelled, AQWaterSample, AQFingerSample } AQVerdict;
typedef enum {
    AQSmall = 1u << 0, AQLarge = 1u << 1, AQThin = 1u << 2,
    AQPulse = 1u << 3, AQBlink = 1u << 4, AQStill = 1u << 5,
    AQSite = 1u << 6, AQFlow = 1u << 7, AQSpray = 1u << 8,
    AQOtherFinger = 1u << 9, AQLowQuality = 1u << 10, AQLowDensity = 1u << 11,
    AQIrregular = 1u << 12, AQWeak = 1u << 13, AQInterrupted = 1u << 14,
    AQTimeout = 1u << 15, AQTap = 1u << 16, AQMotion = 1u << 17,
    AQNoSize = 1u << 18, AQDownhill = 1u << 19, AQModeChange = 1u << 20,
    AQRepeat = 1u << 21, AQCapacity = 1u << 22
} AQRule;

typedef struct {
    uint32_t index, identity, mask;
    AQPhase phase;
    bool missingPosition;
    double x, y, z, pressure, twist, major, minor, quality, density, irregularity;
} AQPoint;

typedef struct {
    // Positive y points toward the bottom of the portrait sensor.
    double x, y, aspect;
} AQGravity;

typedef struct {
    double ms;
    bool anyTouch, cancelAll;
    unsigned count;
    AQPoint points[AQ_PATHS];
} AQInput;

typedef struct {
    double ms, majorMin, majorMean, majorMax, minorMin, minorMean, minorMax;
    double path, distance, excursion, speed, speedCV, alignment, straightness;
    double quality, density, irregularity, score;
    uint32_t samples, rules;
    AQVerdict verdict;
    bool hasGravity;
} AQSummary;

typedef struct {
    unsigned count, before, after;
    AQPoint points[AQ_PATHS];
} AQOutput;

typedef struct {
    AQOutput cancel, begin, current;
    bool passthrough;
    AQLabel finished;
    unsigned summaries;
    AQSummary summary[AQ_PATHS * 2];
} AQPlan;

typedef struct { double low, high, mean; uint32_t count; } AQRange;

typedef struct {
    AQState state;
    AQLabel label;
    bool cancelled, logged, remembered, tracked;
    AQPoint first, last, shown;
    double started, updated, meanSpeed, speedM2, path, excursion, aspect;
    uint32_t intervals, samples, rules;
    AQRange major, minor, quality, density, irregularity;
    AQSummary features;
} AQTrack;

typedef struct { double x, y, until; unsigned rule; } AQSpot;

typedef struct {
    AQSettings settings;
    // Optional admission veto. Existing streams can always end or cancel.
    bool (*canAdmit)(unsigned visible, unsigned cancelling);
    AQGravity gravity;
    AQLabel recording;
    double until, lastReport, evaluated, strictUntil;
    AQTrack tracks[AQ_PATHS];
    AQSpot memory[AQ_SPOTS];
    double arrivals[AQ_PATHS];
    unsigned nextSpot, nextArrival, arrivalCount;
    bool bypass;
} AQEngine;

void AQInit(AQEngine *e, AQSettings settings);
void AQConfigure(AQEngine *e, AQSettings settings, double now, AQPlan *plan);
bool AQRecord(AQEngine *e, AQLabel label, double now, AQPlan *plan);
bool AQProcess(AQEngine *e, const AQInput *input, AQPlan *plan);
void AQTick(AQEngine *e, double now, AQPlan *plan);
void AQFailOpen(AQEngine *e, double now, AQPlan *plan);
unsigned AQVisibleCount(const AQEngine *e);
double AQDeadline(const AQEngine *e);
const char *AQVerdictName(AQVerdict verdict);
void AQRuleNames(uint32_t rules, char *dest, size_t capacity);
