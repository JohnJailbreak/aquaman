#include "AQClassifier.h"
#include <math.h>
#include <string.h>

static double aspect(const AQEngine *e) {
    return e->gravity.aspect >= 1 && e->gravity.aspect <= 4 ? e->gravity.aspect : 1;
}

static void add(AQRange *r, double value) {
    if (value <= 0) return; // Optional zeroes are also what IOHID returns for absent fields.
    if (!r->count) r->low = r->high = value;
    r->low = fmin(r->low, value);
    r->high = fmax(r->high, value);
    if (r->count < UINT32_MAX) ++r->count;
    r->mean += (value - r->mean) / r->count;
}

static double mean(AQRange r) { return r.count ? r.mean : AQ_NO_READING; }

void AQObserve(AQTrack *t, const AQPoint *p, double ms) {
    if (!t->samples) {
        t->started = ms;
        t->first = *p;
    } else {
        double length = hypot(p->x - t->last.x, (p->y - t->last.y) * t->aspect);
        double dt = ms - t->updated;
        t->path += length;
        // A release with no new position contributes time but no speed interval.
        bool release = p->phase == AQUp || p->phase == AQCancel;
        if (dt > 0 && (!release || length > 0) && t->intervals < UINT32_MAX) {
            double speed = length * 1000.0 / dt;
            double delta = speed - t->meanSpeed;
            t->meanSpeed += delta / ++t->intervals;
            t->speedM2 += delta * (speed - t->meanSpeed);
        }
    }
    t->excursion = fmax(t->excursion, hypot(p->x - t->first.x, (p->y - t->first.y) * t->aspect));
    if (t->samples < UINT32_MAX) ++t->samples;
    t->updated = ms;
    t->last = *p;
    if (p->phase == AQUp || p->phase == AQCancel) return;
    add(&t->major, p->major);
    add(&t->minor, p->minor);
    add(&t->quality, p->quality);
    add(&t->density, p->density);
    add(&t->irregularity, p->irregularity);
}

void AQRemember(AQEngine *e, AQTrack *t, unsigned rule, double now) {
    const AQSettings *s = &e->settings;
    double life = rule == AQSite ? s->spotMs : s->blinkMs;
    if (life <= 0 || s->spotWidth <= 0 || t->label != AQNormal) return;
    AQSpot *slot = &e->memory[e->nextSpot++ % AQ_SPOTS];
    *slot = (AQSpot){t->last.x, t->last.y, now + life, rule};
}

unsigned AQNearby(const AQEngine *e, const AQPoint *p, double now) {
    unsigned found = 0;
    for (unsigned i = 0; i < AQ_SPOTS; i++) {
        const AQSpot *m = &e->memory[i];
        if (m->until > now && hypot(p->x - m->x, (p->y - m->y) * aspect(e)) <= e->settings.spotWidth)
            found |= m->rule;
    }
    return found;
}

void AQArrive(AQEngine *e, double now) {
    e->arrivals[e->nextArrival++ % AQ_PATHS] = now;
    if (e->arrivalCount < AQ_PATHS) ++e->arrivalCount;
    unsigned recent = 0;
    for (unsigned i = 0; i < e->arrivalCount; i++) {
        if (now - e->arrivals[i] <= e->settings.sprayWindowMs) ++recent;
    }
    if (recent >= (unsigned)e->settings.sprayCount) e->strictUntil = now + e->settings.sprayMs;
}

static AQSummary measure(const AQEngine *e, const AQTrack *t, double now) {
    double dx = t->last.x - t->first.x;
    double dy = (t->last.y - t->first.y) * t->aspect;
    double distance = hypot(dx, dy);
    double dt = fmax(0, now - t->started);
    double g = hypot(e->gravity.x, e->gravity.y);
    bool projected = g > 0 && g >= e->settings.gravityMin && distance > 0;
    double cv = t->intervals && t->meanSpeed > 0 ?
        sqrt(fmax(0, t->speedM2 / t->intervals)) / t->meanSpeed : 0;
    AQSummary f = {
        .ms = dt, .samples = t->samples,
        .majorMin = t->major.count ? t->major.low : AQ_NO_READING,
        .majorMean = mean(t->major), .majorMax = t->major.count ? t->major.high : AQ_NO_READING,
        .minorMin = t->minor.count ? t->minor.low : AQ_NO_READING,
        .minorMean = mean(t->minor), .minorMax = t->minor.count ? t->minor.high : AQ_NO_READING,
        .quality = mean(t->quality), .density = mean(t->density), .irregularity = mean(t->irregularity),
        .distance = distance, .excursion = t->excursion, .path = t->path,
        .speed = dt > 0 ? t->path * 1000 / dt : 0, .speedCV = cv,
        .straightness = t->path > 0 ? distance / t->path : 0,
        .hasGravity = projected,
        .alignment = projected ? (dx * e->gravity.x + dy * e->gravity.y) / (distance * g) : 0
    };
    return f;
}

AQDecision AQJudge(AQEngine *e, AQTrack *t, double now, bool lifted) {
    const AQSettings *s = &e->settings;
    AQSummary f = measure(e, t, now);
    uint32_t rules = 0;
    // A lift often reports zero radii. Only touching measurements enter the ranges.
    double major = !lifted && t->last.major > 0 ? t->last.major : f.majorMean;
    double minor = !lifted && t->last.minor > 0 ? t->last.minor : f.minorMean;
    if (major < 0 && minor < 0) rules |= AQNoSize;
    if ((major > 0 && major < s->minMajor) || (minor > 0 && minor < s->minMinor)) rules |= AQSmall;
    if ((major > 0 && major > s->maxMajor) || (minor > 0 && minor > s->maxMinor)) rules |= AQLarge;
    if (major > 0 && minor > 0 && minor / major < s->minRatio) rules |= AQThin;
    if (f.quality >= 0 && f.quality < s->minQuality) rules |= AQLowQuality;
    if (f.density >= 0 && f.density < s->minDensity) rules |= AQLowDensity;
    if (f.irregularity >= 0 && f.irregularity > s->maxIrregularity) rules |= AQIrregular;
    if (lifted && f.ms < s->tapMs) rules |= AQPulse;
    if (lifted && f.ms < s->holdMs && f.ms >= s->tapMs) rules |= AQTap;
    bool jitter = f.excursion > s->jitter || t->major.high - t->major.low > s->radiusJitter ||
                  t->minor.high - t->minor.low > s->radiusJitter;
    if (!jitter && f.ms >= s->stillMs) {
        rules |= AQStill;
        if (!t->remembered || lifted) AQRemember(e, t, AQSite, now);
        t->remembered = true;
    }
    if (f.excursion >= s->swipeWidth) rules |= AQMotion;
    bool downhill = f.hasGravity && f.alignment >= s->flowCos &&
                    f.straightness >= s->flowStraight && f.speed >= s->flowMin && f.speed <= s->flowMax;
    if (downhill) {
        rules |= AQDownhill;
        if (f.ms >= s->flowMs && t->intervals >= s->flowSamples && f.speedCV <= s->flowCV) rules |= AQFlow;
    }
    if (now < e->strictUntil) rules |= AQSpray;

    // Weights control ranking. All cutoffs and the penalties for repeat, site and spray
    // evidence come from the live settings. Neutral missing signals add no points.
    double score = 42;
    if (major > 0) {
        double center = (s->maxMajor + s->minMajor) * 0.5;
        score += 17 + 6 * fmax(0, 1 - fabs(major - center) / (center - s->minMajor));
    }
    if (minor > 0) score += 4;
    if (jitter) score += 11;
    if (rules & AQMotion) score += 19;
    if (f.quality >= 0) score += (rules & AQLowQuality) ? -18 : 3;
    if (f.density >= 0) score += (rules & AQLowDensity) ? -18 : 3;
    if (f.irregularity >= 0) score += (rules & AQIrregular) ? -18 : 3;
    if (t->rules & AQBlink) score -= s->blinkPenalty;
    else if ((t->rules & AQRepeat) && !jitter) score -= s->blinkPenalty * .5;
    if (t->rules & AQSite) score -= s->spotPenalty;
    if (rules & (AQSmall | AQLarge | AQThin | AQFlow | AQStill | AQPulse)) score = 0;
    f.score = fmax(0, fmin(100, score));
    double required = s->minScore;
    if (t->state == AQVisible) required -= s->keepMargin;
    else if (rules & AQSpray) required += s->sprayPenalty;
    if (f.score < required) rules |= AQWeak;
    t->rules |= rules;
    f.rules = t->rules;
    t->features = f;

    if (rules & (AQPulse | AQStill | AQFlow)) return AQReject;
    if (rules & (AQSmall | AQLarge | AQThin | AQWeak)) {
        // A new fingertip may start small before spreading.
        return (lifted || t->state == AQVisible) ? AQReject : AQWait;
    }
    if (t->state == AQVisible) return AQAdmit;
    if (downhill && (!lifted || f.excursion >= s->swipeWidth) &&
        (t->intervals < s->flowSamples || f.ms < s->flowMs) &&
        (t->intervals < 2 || f.speedCV <= s->flowCV)) return lifted ? AQReject : AQWait;
    if (lifted) return AQAdmit;
    if (f.ms < s->holdMs || !jitter) return AQWait;
    return AQAdmit;
}

const char *AQVerdictName(AQVerdict v) {
    switch (v) {
        case AQRejected: return "reject";
        case AQAccepted: return "accept";
        case AQCancelled: return "cancel";
        case AQWaterSample: return "water";
        case AQFingerSample: return "wet-finger";
    }
    return "unknown";
}

void AQRuleNames(uint32_t rules, char *dest, size_t capacity) {
    static const char *const names[] = {
        "small", "large", "thin", "pulse", "blink", "still", "spot", "flow", "spray",
        "single", "quality", "density", "irregular", "score", "interrupted", "timeout",
        "tap", "motion", "size-unavailable", "downhill", "mode-change", "repeat", "capacity"
    };
    if (!capacity) return;
    size_t used = 0;
    dest[0] = 0;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        if (!(rules & (1u << i))) continue;
        size_t n = strlen(names[i]);
        if (used + n + (used != 0) >= capacity) break;
        if (used) dest[used++] = ',';
        memcpy(dest + used, names[i], n);
        used += n;
    }
    if (!used && capacity >= 5) { memcpy(dest, "none", 4); used = 4; }
    dest[used] = 0;
}
