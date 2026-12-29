#pragma once
#include "AQEngine.h"

#define AQ_SAMPLE_CAP 512
#define AQ_MIN_SAMPLES 3
typedef enum {
    AQMajor, AQMinor, AQRatio, AQDuration, AQQuality, AQDensity, AQIrregularity,
    AQSpeed, AQExcursion, AQVariation, AQMetricCount
} AQMetric;

typedef struct {
    unsigned total, count;
    double values[AQMetricCount][AQ_SAMPLE_CAP];
} AQCapture;
typedef struct { unsigned n; double low, median, high; } AQPercentiles;
typedef struct {
    AQLabel label;
    unsigned count, total;
    AQPercentiles metric[AQMetricCount];
} AQProfile;

extern const char *const AQMetricKeys[AQMetricCount];
void AQCollect(AQCapture *capture, const AQSummary *summary);
AQProfile AQProfileFor(AQCapture *capture, AQLabel label);
unsigned AQSuggest(const AQSettings *current, const AQProfile *water, const AQProfile *finger,
                   AQSettings *proposed);
