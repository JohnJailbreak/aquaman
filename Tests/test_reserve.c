#include "AQHID.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned available[AQ_PATHS + 1];
static unsigned live, peak;

static bool ready(unsigned count, unsigned cancelling) {
    for (unsigned n = 1; n <= AQ_PATHS; ++n)
        if (available[n] < AQReserveMinimum(n, count, cancelling)) return false;
    return true;
}

static void audit(const AQOutput *out) {
    if (!out->count) return;
    assert(out->before == (unsigned)__builtin_popcount(live));
    for (unsigned i = 0; i < out->count; ++i) {
        const AQPoint *q = &out->points[i];
        unsigned bit = 1u << q->index;
        if (q->phase == AQDown) {
            assert(!(live & bit));
            live |= bit;
        } else {
            assert(live & bit);
            if (q->phase == AQCancel || q->phase == AQUp) live &= ~bit;
        }
    }
    assert(out->after == (unsigned)__builtin_popcount(live));
}

static void spend(const AQPlan *plan, bool hardware) {
    assert(!plan->passthrough);
    AQTimes times;
    assert(AQSequence(plan, 2000, 1000, 8, &times));
    AQBatch extra = AQExtras(plan, &times, hardware);
    assert(extra.count <= (hardware ? 2u : 3u));
    if (peak < extra.count) peak = extra.count;
    uint64_t previous = 1000;
    for (unsigned i = 0; i < extra.count; ++i) {
        const AQExtra *step = &extra.items[i];
        unsigned size = step->frame->count;
        assert(size >= 1 && size <= AQ_PATHS && available[size]);
        assert(step->timestamp > previous);
        previous = step->timestamp;
        --available[size];
        audit(step->frame);
    }
    if (hardware) audit(&plan->current);
    for (unsigned n = 1; n <= (unsigned)__builtin_popcount(live); ++n)
        assert(available[n]); // even if the producer is still starved
}

static AQPoint contact(unsigned index, AQPhase phase, double x, double radius) {
    return (AQPoint){.index=index, .identity=100+index, .phase=phase, .x=x, .y=.5,
                     .major=radius,.minor=radius*.8};
}

static void report(AQEngine *e, AQInput *in, AQPlan *p) {
    assert(AQProcess(e,in,p));
    spend(p,true);
    assert(AQVisibleCount(e) == (unsigned)__builtin_popcount(live));
}

static void setup(AQEngine *e) {
    AQSettings s = AQDefaults();
    s.timeoutMs = 1000; s.enabled = 1; s.single = 0;
    AQInit(e, s);
    e->canAdmit = ready;
    live = peak = 0;
    memset(available, 0, sizeof available);
    available[1] = 4;
    AQPlan p;
    AQInput in = {.ms=0, .anyTouch=true, .count=1};
    in.points[0] = contact(1,AQDown,.1,5);
    report(e,&in,&p);
    in.points[0] = contact(1,AQMove,.2,5); in.ms = 80;
    report(e,&in,&p);
    assert(live == 2 && available[1] == 3);
}

// The first swipe goes silent just as two delayed contacts qualify. A timer
// has no physical hand to reuse, so it needs cancel, begin and current.
static void simultaneous(unsigned oldSpares) {
    AQEngine e; AQPlan p;
    setup(&e);
    available[1] = oldSpares;
    available[2] = 3;
    AQInput in = {.ms=1000, .anyTouch=true, .count=2};
    for (unsigned j = 0; j < 2; ++j) in.points[j] = contact(2+j,AQDown,.3+.1*j,5);
    report(&e,&in,&p);
    in.ms = 1060;
    for (unsigned j = 0; j < 2; ++j) in.points[j] = contact(2+j,AQMove,.4+.1*j,5);
    report(&e,&in,&p);
    AQTick(&e,1080,&p);
    spend(&p,false);
    assert(p.cancel.count == 1 && p.cancel.points[0].phase == AQCancel);
    if (oldSpares == 1) {
        assert(!live && !p.begin.count && !p.current.count);
    } else {
        assert(peak == 3 && live == 12 && p.begin.count == 2 && p.current.count == 2);
        assert(available[1] == 1 && available[2] == 1);
    }
    in.ms = 1090;
    in.points[0].phase = AQUp;
    report(&e,&in,&p);
    AQInput cancel = {.ms=1100,.cancelAll=true};
    report(&e,&cancel,&p);
    assert(!live && !AQVisibleCount(&e));
}

static void spray(void) {
    AQEngine e; AQPlan p;
    setup(&e);
    // Only a single cancellation is left. The established swipe must keep
    // moving through repeated full hands containing a second plausible finger.
    available[1] = 1;
    AQInput in = {.ms=80,.count=AQ_PATHS,.anyTouch=true};
    for (unsigned wave = 0; wave < 256; ++wave) {
        const AQPhase phases[] = { AQDown, AQMove, AQUp };
        for (unsigned step = 0; step < 3; ++step) {
            in.ms += step == 1 ? 85 : 10;
            in.points[0] = contact(1,AQMove,.2 + .001*wave,5);
            in.points[1] = contact(2,phases[step],step ? .9 : .6,6);
            for (unsigned i = 2; i < AQ_PATHS; ++i)
                in.points[i] = contact(i+1,phases[step],.05*i,.3);
            report(&e,&in,&p);
            assert(live == 2 && !p.cancel.count && !p.begin.count && p.current.count == 1);
            if (step == 2) {
                assert(p.summaries == AQ_PATHS-1);
                assert((p.summary[0].rules & (AQSpray|AQCapacity)) == (AQSpray|AQCapacity));
            }
        }
    }
    AQTick(&e,in.ms + 1000,&p);
    spend(&p,false);
    assert(!live && !AQVisibleCount(&e) && !available[1]);
    in.ms += 1010; in.count=1; in.anyTouch=false;
    in.points[0].phase=AQUp;
    report(&e,&in,&p); // physical lift following the timeout stays invisible
}

int main(void) {
    for (unsigned mask = 0; mask < 8; ++mask) {
        AQPlan p = {0}; AQTimes t = {0};
        p.cancel.count = mask & 1; p.begin.count = mask & 2; p.current.count = mask & 4;
        assert(AQExtras(&p,&t,false).count == (unsigned)__builtin_popcount(mask));
        assert(AQExtras(&p,&t,true).count == (unsigned)__builtin_popcount(mask & 3));
    }
    for (unsigned n = 1; n <= AQ_PATHS; ++n)
        for (unsigned old = 0; old <= AQ_PATHS; ++old)
            for (unsigned size = 1; size <= AQ_PATHS; ++size) {
                unsigned cost = (unsigned)(size == old) + (size == n ? 2u : 0u);
                assert(AQReserveMinimum(size,n,old) == cost + (unsigned)(size <= n));
            }
    simultaneous(1);
    simultaneous(2);
    spray();
    puts("Reserve checks passed for all hand sizes, three-frame recovery and 256 spray bursts");
    return 0;
}
