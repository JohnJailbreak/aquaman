#include "AQEngine.h"
#include "AQClassifier.h"
#include <math.h>
#include <string.h>

static bool visible(const AQTrack *t) { return t->state == AQVisible || t->state == AQStock; }
static bool terminal(const AQPoint *p) { return p->phase == AQUp || p->phase == AQCancel; }

unsigned AQVisibleCount(const AQEngine *e) {
    unsigned n = 0;
    for (unsigned i = 0; i < AQ_PATHS; i++) n += visible(&e->tracks[i]);
    return n;
}

static int locate(const AQEngine *e, uint32_t index) {
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        if (e->tracks[i].state && e->tracks[i].last.index == index) return (int)i;
    }
    return -1;
}

static int available(const AQEngine *e) {
    for (unsigned i = 0; i < AQ_PATHS; ++i) if (!e->tracks[i].state) return (int)i;
    return -1;
}

static bool valid(const AQInput *f) {
    if (!f || !isfinite(f->ms) || f->ms < 0 || f->count > AQ_PATHS ||
        (!f->count && f->anyTouch && !f->cancelAll)) return false;
    for (unsigned i = 0; i < f->count; i++) {
        const AQPoint *p = &f->points[i];
        if (p->phase < AQDown || p->phase > AQStationary ||
            (!f->cancelAll && !f->anyTouch && !terminal(p))) return false;
        if (!isfinite(p->x) || !isfinite(p->y) || p->x < -0.25 || p->x > 1.25 ||
            p->y < -0.25 || p->y > 1.25 || !isfinite(p->pressure) || !isfinite(p->twist) ||
            !isfinite(p->z) || !isfinite(p->major) || !isfinite(p->minor) ||
            !isfinite(p->quality) || !isfinite(p->density) || !isfinite(p->irregularity) ||
            p->major < 0 || p->minor < 0) return false;
        for (unsigned j = 0; j < i; j++) if (f->points[j].index == p->index) return false;
    }
    return true;
}

static void startPlan(AQPlan *p) {
    // Only counters are live until an element is appended.
    p->cancel.count = p->begin.count = p->current.count = p->summaries = 0;
    p->cancel.before = p->cancel.after = p->begin.before = p->begin.after = 0;
    p->current.before = p->current.after = 0;
    p->passthrough = false;
    p->finished = AQNormal;
}

static void append(AQOutput *out, AQPoint point, AQPhase phase) {
    point.phase = phase;
    if (out->count < AQ_PATHS) out->points[out->count++] = point;
}

static void finish(AQEngine *e, AQTrack *t, double ms, unsigned cause, AQPlan *p) {
    if (!t->tracked || t->logged) return;
    t->logged = true;
    t->rules |= cause;
    bool lifted = t->last.phase == AQUp;
    AQJudge(e, t, ms, lifted);
    AQSummary f = t->features;
    if (t->label != AQNormal) f.verdict = t->label == AQWater ? AQWaterSample : AQFingerSample;
    else if (t->cancelled) f.verdict = AQCancelled;
    else if (t->state == AQVisible) f.verdict = AQAccepted;
    else f.verdict = AQRejected;
    if (!cause && lifted && f.excursion < e->settings.swipeWidth) {
        if (f.verdict == AQRejected && (f.rules & (AQPulse | AQSmall | AQLarge | AQThin | AQTap)))
            AQRemember(e, t, AQBlink, ms);
        else if (f.verdict == AQAccepted && (f.rules & AQTap))
            AQRemember(e, t, (f.rules & AQRepeat) ? AQBlink : AQRepeat, ms);
    }
    if (p->summaries < AQ_PATHS * 2) p->summary[p->summaries++] = f;
}

// Build a complete cancellation snapshot before changing any path's visibility.
static void cancelMask(AQEngine *e, unsigned bits, double now, unsigned cause,
                       bool discard, AQPlan *p) {
    if (!bits) return;
    AQOutput *out = &p->cancel;
    out->before = AQVisibleCount(e);
    for (unsigned i = 0; i < AQ_PATHS; i++) {
        AQTrack *t = &e->tracks[i];
        if (visible(t)) append(out, t->shown, bits & (1u << i) ? AQCancel : AQStationary);
        if (!(bits & (1u << i)) || !t->state) continue;
        t->cancelled |= visible(t);
        finish(e, t, now, cause, p);
        t->state = discard ? AQFree : AQHidden;
    }
    out->after = AQVisibleCount(e);
    if (out->before == out->after) out->count = 0;
}

static void clearHistory(AQEngine *e) {
    memset(e->memory, 0, sizeof e->memory);
    e->nextSpot = e->arrivalCount = e->nextArrival = 0;
    e->strictUntil = 0;
}

void AQInit(AQEngine *e, AQSettings settings) {
    memset(e, 0, sizeof *e);
    e->settings = AQValid(&settings) ? settings : AQDefaults();
    e->gravity.aspect = 844.0 / 390.0;
}

static void stopRecording(AQEngine *e, double now, AQPlan *p) {
    p->finished = e->recording;
    for (unsigned i = 0; i < AQ_PATHS; i++) {
        AQTrack *t = &e->tracks[i];
        if (t->state && t->label == e->recording) {
            finish(e, t, now, 0, p);
            t->state = AQHidden;
        }
    }
    e->recording = AQNormal;
    e->until = 0;
    clearHistory(e);
}

bool AQRecord(AQEngine *e, AQLabel label, double now, AQPlan *p) {
    startPlan(p);
    if (!isfinite(now) || now < 0 || label < AQNormal || label > AQFinger) return false;
    if (label == AQNormal) {
        if (!e->recording) return false;
        stopRecording(e, fmin(now, e->until), p);
        return true;
    }
    if (e->recording || e->bypass) return false;
    cancelMask(e, (1u << AQ_PATHS) - 1, now, AQModeChange, false, p);
    clearHistory(e);
    e->recording = label;
    e->until = now + AQ_CAPTURE_MS;
    e->evaluated = now;
    return true;
}

static bool better(const AQTrack *t, const AQTrack *best) {
    if (!best) return true;
    if (t->features.score != best->features.score) return t->features.score > best->features.score;
    if (t->started != best->started) return t->started < best->started;
    return t->last.index < best->last.index;
}

void AQConfigure(AQEngine *e, AQSettings settings, double now, AQPlan *p) {
    startPlan(p);
    if (!AQValid(&settings)) return;
    if (e->settings.enabled != settings.enabled) clearHistory(e);
    if (settings.enabled == 0 && !e->recording) {
        for (unsigned i = 0; i < AQ_PATHS; i++) {
            AQTrack *t = &e->tracks[i];
            if (t->state == AQPending) {
                finish(e, t, now, AQModeChange, p);
                t->state = AQHidden;
            } else if (t->state == AQVisible) {
                // A visible path keeps its original physical end after mode-off.
                finish(e, t, now, AQModeChange, p);
                t->state = AQStock;
            }
        }
    }
    e->settings = settings;
    if (settings.enabled != 0 && settings.single != 0 && AQVisibleCount(e) > 1) {
        unsigned mask = 0;
        int winner = -1;
        for (unsigned i = 0; i < AQ_PATHS; ++i) {
            AQTrack *t = &e->tracks[i];
            if (!visible(t)) continue;
            mask |= 1u << i;
            if (winner < 0 || better(t, &e->tracks[winner])) winner = (int)i;
        }
        if (winner >= 0) cancelMask(e, mask & ~(1u << winner), now, AQOtherFinger, false, p);
    }
}

void AQFailOpen(AQEngine *e, double now, AQPlan *p) {
    startPlan(p);
    if (e->recording) stopRecording(e, fmin(now, e->until), p);
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        AQTrack *t = &e->tracks[i];
        if (!t->state) continue;
        finish(e, t, now, AQInterrupted, p);
        t->state = visible(t) ? AQStock : AQFree;
    }
    clearHistory(e);
    e->bypass = true;
    p->passthrough = true;
}

static bool cleanStock(const AQEngine *e) {
    if (e->settings.enabled != 0 || e->recording) return false;
    for (unsigned i = 0; i < AQ_PATHS; ++i)
        if (e->tracks[i].state && e->tracks[i].state != AQStock) return false;
    return true;
}

// In stock mode only mirror the currently visible indices, for a calibration
// request that arrives between a physical down and up. Never change the report.
static void stock(AQEngine *e, const AQInput *f, AQPlan *p) {
    p->passthrough = true;
    if (f->cancelAll || !f->anyTouch) {
        for (unsigned i = 0; i < AQ_PATHS; i++) e->tracks[i].state = AQFree;
        e->bypass = false;
        return;
    }
    for (unsigned i = 0; i < f->count; ++i) {
        const AQPoint *q = &f->points[i];
        int slot = locate(e, q->index);
        if (terminal(q)) {
            if (slot >= 0) e->tracks[slot].state = AQFree;
            continue;
        }
        if (slot < 0) slot = available(e);
        if (slot < 0) continue;
        AQTrack *t = &e->tracks[slot];
        if (t->state != AQStock || q->phase == AQDown) {
            *t = (AQTrack){ .state = AQStock, .started = f->ms, .first = *q };
        }
        t->last = t->shown = *q;
        t->updated = f->ms;
    }
}

static void openTrack(AQEngine *e, AQTrack *t, const AQPoint *point, double now) {
    bool filter = e->settings.enabled != 0 || e->recording;
    *t = (AQTrack){ .state = filter ? AQPending : AQStock, .tracked = filter,
                    .label = e->recording, .aspect = e->gravity.aspect };
    if (t->aspect < 1 || t->aspect > 4 || !isfinite(t->aspect)) t->aspect = 1;
    if (filter) {
        t->rules = AQNearby(e, point, now);
        AQArrive(e, now);
    }
}

// All new contacts have been counted by this point. Input array order cannot
// elect the winner, and an existing visible stream is never preempted on score.
static unsigned elect(AQEngine *e, unsigned candidates, AQPlan *plan) {
    if (!candidates || e->recording) return 0;
    if (e->settings.single != 0) {
        int best = -1;
        if (!AQVisibleCount(e)) {
            for (unsigned i = 0; i < AQ_PATHS; i++) {
                if ((candidates & (1u << i)) && (best < 0 || better(&e->tracks[i], &e->tracks[best])))
                    best = (int)i;
            }
        }
        unsigned winner = best < 0 ? 0 : 1u << best;
        for (unsigned i = 0; i < AQ_PATHS; i++) {
            if (!(candidates & ~winner & (1u << i))) continue;
            AQTrack *t = &e->tracks[i];
            t->rules |= AQOtherFinger;
            t->state = AQHidden;
        }
        candidates = winner;
    }
    if (!candidates) return 0;
    AQOutput *out = &plan->begin;
    out->before = AQVisibleCount(e);
    unsigned size = out->before + (unsigned)__builtin_popcount(candidates);
    if (e->canAdmit && !e->canAdmit(size, plan->cancel.count)) {
        // Never expose an orphan move/up if a deferred begin cannot be built.
        for (unsigned i = 0; i < AQ_PATHS; ++i) {
            if (!(candidates & (1u << i))) continue;
            e->tracks[i].rules |= AQCapacity;
            e->tracks[i].state = AQHidden;
        }
        return 0;
    }
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        AQTrack *t = &e->tracks[i];
        if (visible(t)) append(out, t->shown, AQStationary);
        if (candidates & (1u << i)) {
            t->state = AQVisible;
            t->shown = t->first;
            append(out, t->shown, AQDown);
        }
    }
    out->after = AQVisibleCount(e);
    return candidates;
}

bool AQProcess(AQEngine *e, const AQInput *f, AQPlan *plan) {
    startPlan(plan);
    if (!valid(f) || (f->ms < e->lastReport && !e->bypass)) return false;
    if (e->recording && f->ms >= e->until) stopRecording(e, e->until, plan);
    e->lastReport = f->ms;
    e->evaluated = fmax(e->evaluated, f->ms);
    if (cleanStock(e) || e->bypass) {
        stock(e, f, plan);
        return true;
    }
    if (f->cancelAll) {
        cancelMask(e, (1u << AQ_PATHS) - 1, f->ms, AQInterrupted, true, plan);
        return true;
    }
    unsigned stale = 0, occupied = 0, newCount = 0;
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        const AQTrack *t = &e->tracks[i];
        if (!t->state) continue;
        const AQPoint *match = NULL;
        for (unsigned k = 0; k < f->count; ++k)
            if (f->points[k].index == t->last.index) match = &f->points[k];
        bool replaced = match && (match->phase == AQDown ||
            (match->identity && t->last.identity && t->last.identity != match->identity && !terminal(match)));
        if (replaced || (!match && !f->anyTouch)) stale |= 1u << i;
        else ++occupied;
    }
    for (unsigned k = 0; k < f->count; k++) {
        const AQPoint *q = &f->points[k];
        int old = locate(e, q->index);
        if (!terminal(q) && (old < 0 || (stale & (1u << old)))) ++newCount;
    }
    if (occupied + newCount > AQ_PATHS) return false;
    cancelMask(e, stale, f->ms, AQInterrupted, true, plan);

    int slots[AQ_PATHS];
    for (unsigned k = 0; k < f->count; ++k) {
        const AQPoint *q = &f->points[k];
        int slot = locate(e, q->index);
        if (slot < 0 && !terminal(q)) {
            slot = available(e);
            if (slot < 0) return false;
            openTrack(e, &e->tracks[slot], q, f->ms);
        }
        slots[k] = slot;
        if (slot < 0) continue;
        AQTrack *t = &e->tracks[slot];
        AQPoint restored = *q;
        if (terminal(q) && q->missingPosition) {
            restored.x = t->last.x;
            restored.y = t->last.y;
        }
        if (t->state == AQVisible || (t->state == AQStock && terminal(q)))
            restored.identity = t->shown.identity;
        else if (t->samples && (terminal(q) || !q->identity))
            restored.identity = t->last.identity;
        if (t->state == AQPending && t->samples && !t->first.identity)
            t->first.identity = restored.identity;
        q = &restored;
        if (t->tracked && !t->logged) AQObserve(t, q, f->ms);
        else { t->last = *q; t->updated = f->ms; }
    }

    unsigned candidates = 0, revoke = 0;
    for (unsigned k = 0; k < f->count; k++) {
        if (slots[k] < 0) continue;
        unsigned i = (unsigned)slots[k];
        AQTrack *t = &e->tracks[i];
        if (t->state != AQPending && t->state != AQVisible) continue;
        if (t->last.phase == AQCancel) continue;
        AQDecision decision = AQJudge(e, t, f->ms, t->last.phase == AQUp);
        if (e->recording) continue;
        if (t->state == AQVisible && decision == AQReject) revoke |= 1u << i;
        if (t->state != AQPending) continue;
        if (decision == AQReject) t->state = AQHidden;
        if (decision == AQAdmit) candidates |= 1u << i;
    }
    unsigned admitted = elect(e, candidates, plan);
    AQOutput *out = &plan->current;
    out->before = AQVisibleCount(e);
    for (unsigned k = 0; k < f->count; ++k) {
        if (slots[k] < 0) continue;
        unsigned i = (unsigned)slots[k];
        AQTrack *t = &e->tracks[i];
        const AQPoint *q = &t->last;
        if (visible(t)) {
            AQPhase phase = q->phase;
            if (revoke & (1u << i)) phase = AQCancel;
            if ((admitted & (1u << i)) && !terminal(q)) phase = AQMove;
            append(out, *q, phase);
            t->shown = *q;
            if (phase == AQCancel) {
                t->cancelled = true;
                t->state = AQHidden;
            }
        }
        if (terminal(q)) {
            finish(e, t, f->ms, q->phase == AQCancel ? AQInterrupted : 0, plan);
            t->state = AQFree;
        }
    }
    out->after = AQVisibleCount(e);
    // Stock down edges that shared a frame with draining contacts were not
    // visible before this report.
    for (unsigned i = 0; i < out->count; i++)
        if (out->points[i].phase == AQDown && out->before) --out->before;
    return true;
}

void AQTick(AQEngine *e, double now, AQPlan *plan) {
    startPlan(plan);
    if (!isfinite(now) || now < 0) return;
    e->evaluated = fmax(e->evaluated, now);
    if (e->recording) {
        if (now >= e->until) stopRecording(e, e->until, plan);
        return;
    }
    if (e->bypass || cleanStock(e)) return;
    unsigned expire = 0, candidates = 0;
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        AQTrack *t = &e->tracks[i];
        if (!t->state) continue;
        if (now - t->updated >= e->settings.timeoutMs) {
            expire |= 1u << i;
            continue;
        }
        if (t->state == AQPending) {
            AQDecision d = AQJudge(e, t, now, false);
            if (d == AQAdmit) candidates |= 1u << i;
            if (d == AQReject) t->state = AQHidden;
        }
    }
    cancelMask(e, expire, now, AQTimeout, false, plan);
    // Expired paths are retained as tombstones until lift or the next down.
    // Prevent an already expired physical path from scheduling a busy timer.
    for (unsigned i = 0; i < AQ_PATHS; ++i)
        if (expire & (1u << i)) e->tracks[i].logged = true;
    unsigned started = elect(e, candidates, plan);
    if (!started) return;
    AQOutput *out = &plan->current;
    out->before = out->after = AQVisibleCount(e);
    bool motion = false;
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        AQTrack *t = &e->tracks[i];
        if (!visible(t)) continue;
        bool update = (started & (1u << i)) &&
            (t->last.x != t->shown.x || t->last.y != t->shown.y || t->last.pressure != t->shown.pressure);
        if (update) { t->shown = t->last; motion = true; }
        append(out, t->shown, update ? AQMove : AQStationary);
    }
    if (!motion) out->count = 0;
}

double AQDeadline(const AQEngine *e) {
    if (e->recording) return e->until;
    if (e->bypass || cleanStock(e)) return INFINITY;
    double next = INFINITY;
    for (unsigned i = 0; i < AQ_PATHS; i++) {
        const AQTrack *t = &e->tracks[i];
        if (!t->state || (t->state == AQHidden && t->logged)) continue;
        next = fmin(next, t->updated + e->settings.timeoutMs);
        if (t->state != AQPending) continue;
        const double deadlines[] = {t->started + e->settings.holdMs, t->started + e->settings.stillMs,
                                    t->started + e->settings.flowMs, e->strictUntil};
        for (size_t j = 0; j < sizeof deadlines / sizeof *deadlines; j++)
            if (deadlines[j] > e->evaluated) next = fmin(next, deadlines[j]);
    }
    return next;
}
