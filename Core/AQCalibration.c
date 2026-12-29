#include "AQCalibration.h"
#include <math.h>
#include <stdlib.h>

const char *const AQMetricKeys[AQMetricCount] = {
    "major", "minor", "ratio", "durationMs", "quality", "density",
    "irregularity", "speed", "excursion", "radiusSpan"
};

void AQCollect(AQCapture *c, const AQSummary *s) {
    if (s->verdict != AQWaterSample && s->verdict != AQFingerSample) return;
    if (c->total < UINT32_MAX) ++c->total;
    if (c->count >= AQ_SAMPLE_CAP) return;
    unsigned i = c->count++;
    c->values[AQMajor][i] = s->majorMean;
    c->values[AQMinor][i] = s->minorMean;
    c->values[AQRatio][i] = s->majorMean > 0 && s->minorMean > 0 ? s->minorMean / s->majorMean : AQ_NO_READING;
    c->values[AQDuration][i] = s->ms;
    c->values[AQQuality][i] = s->quality;
    c->values[AQDensity][i] = s->density;
    c->values[AQIrregularity][i] = s->irregularity;
    c->values[AQSpeed][i] = s->speed;
    c->values[AQExcursion][i] = s->excursion;
    c->values[AQVariation][i] = s->majorMean > 0 ? s->majorMax - s->majorMin : AQ_NO_READING;
}

static int ascending(const void *a, const void *b) {
    double l = *(const double *)a, r = *(const double *)b;
    return (l > r) - (l < r);
}

AQProfile AQProfileFor(AQCapture *c, AQLabel label) {
    AQProfile profile = { .label = label, .count = c->count, .total = c->total };
    for (unsigned k = 0; k < AQMetricCount; k++) {
        double *v = c->values[k];
        unsigned n = 0;
        for (unsigned i = 0; i < c->count && i < AQ_SAMPLE_CAP; ++i)
            if (isfinite(v[i]) && v[i] >= 0) v[n++] = v[i];
        if (!n) continue;
        qsort(v, n, sizeof(double), ascending);
        profile.metric[k] = (AQPercentiles){
            .n=n, .low=v[(n-1)/20], .median=(v[(n-1)/2]+v[n/2])*.5,
            .high=v[(19*(n-1)+19)/20]
        };
    }
    return profile;
}

static bool reliable(AQPercentiles p) {
    return p.n >= AQ_MIN_SAMPLES && p.n <= AQ_SAMPLE_CAP && isfinite(p.low) &&
           isfinite(p.median) && isfinite(p.high) && p.low >= 0 &&
           p.low <= p.median && p.median <= p.high;
}

// Keep a margin outside the wet-finger distribution. Move into a measured
// separation gap only when the two tails are ordered.
static double minimum(double current, AQPercentiles w, AQPercentiles f) {
    if (reliable(f) && f.low > 0) {
        if (reliable(w) && w.high < f.low) return fmin(.95*f.low, .5*(w.high + f.low));
        return .75*f.low;
    }
    return current;
}

static double maximum(double current, AQPercentiles w, AQPercentiles f) {
    if (reliable(f) && f.high > 0) {
        if (reliable(w) && w.low > f.high) return fmax(1.05*f.high, .5*(w.low + f.high));
        return 1.35*f.high;
    }
    return current;
}

unsigned AQSuggest(const AQSettings *current, const AQProfile *water, const AQProfile *finger,
                   AQSettings *proposed) {
    *proposed = *current;
    const AQPercentiles *w = water->metric, *f = finger->metric;
    AQSettings candidate = *current;
    if (reliable(f[AQMajor])) {
        candidate.minMajor = minimum(current->minMajor, w[AQMajor], f[AQMajor]);
        candidate.maxMajor = maximum(current->maxMajor, w[AQMajor], f[AQMajor]);
    }
    if (reliable(f[AQMinor])) {
        candidate.minMinor = minimum(current->minMinor, w[AQMinor], f[AQMinor]);
        candidate.maxMinor = maximum(current->maxMinor, w[AQMinor], f[AQMinor]);
    }
    candidate.minRatio = minimum(current->minRatio, w[AQRatio], f[AQRatio]);
    candidate.minQuality = minimum(current->minQuality, w[AQQuality], f[AQQuality]);
    candidate.minDensity = minimum(current->minDensity, w[AQDensity], f[AQDensity]);
    candidate.maxIrregularity = maximum(current->maxIrregularity, w[AQIrregularity], f[AQIrregularity]);
    if (reliable(f[AQDuration])) {
        double t = minimum(current->tapMs, w[AQDuration], f[AQDuration]);
        candidate.tapMs = round(fmin(t, fmin(current->holdMs, current->stillMs)));
    }
    // Water-only observations can bound the jitter of a still spot without
    // assuming the radii or timing of the user's finger.
    if (reliable(w[AQExcursion]) && w[AQExcursion].median < current->swipeWidth) {
        double limit = reliable(f[AQExcursion]) ? .5*f[AQExcursion].median : current->jitter * 2;
        if (limit > 0) candidate.jitter = fmin(limit, fmax(current->jitter * .5, w[AQExcursion].median * 1.5));
    }
    if (reliable(w[AQVariation]) && w[AQVariation].median <= 2*current->radiusJitter) {
        double limit = reliable(f[AQVariation]) ? .5*f[AQVariation].median : current->radiusJitter * 2;
        if (limit > 0) candidate.radiusJitter = fmin(limit, fmax(.5*current->radiusJitter, w[AQVariation].median * 1.5));
    }
    unsigned changes = 0;
    for (size_t i = 0; i < AQSettingsCount; ++i) {
        const AQSetting *d = AQSettingsTable + i;
        double old = AQGet(current,d), next = AQGet(&candidate,d);
        if (old == next || !isfinite(next) || next < d->low || next > d->high) continue;
        next = round(next * 100000.0) / 100000.0;
        if (old != next && AQSet(proposed,d,next)) ++changes;
    }
    if (!AQValid(proposed)) { *proposed = *current; return 0; }
    return changes;
}
