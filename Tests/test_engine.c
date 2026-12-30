#include "AQEngine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LEN(x) (sizeof(x) / sizeof *(x))
static AQEngine e;
static AQPlan plan;
static unsigned long checks;
static AQPoint point(unsigned index, AQPhase phase, double x, double y, double r) {
    return (AQPoint){.index=index, .identity=index+20, .phase=phase, .x=x, .y=y,
                     .major=r, .minor=r * .75};
}

static void init(void) {
    AQSettings s = AQDefaults();
    s.enabled = 1;
    AQInit(&e, s);
    e.gravity = (AQGravity){0, 1, 2};
}

static void sendFrame(double ms, AQPoint *points, unsigned count) {
    AQInput in = { .ms = ms, .count = count };
    for (unsigned i = 0; i < count; ++i) {
        in.points[i] = points[i];
        in.anyTouch |= points[i].phase != AQUp && points[i].phase != AQCancel;
    }
    assert(AQProcess(&e, &in, &plan));
    ++checks;
}

static void one(double ms, AQPhase phase, double x, double y, double radius) {
    AQPoint p = point(1, phase, x, y, radius);
    sendFrame(ms, &p, 1);
}

static void invisible(void) {
    assert(!plan.passthrough && !plan.begin.count && !plan.cancel.count && !plan.current.count);
}
static void verdict(AQVerdict v, unsigned rule) {
    assert(plan.summaries == 1);
    assert(plan.summary[0].verdict == v);
    assert((plan.summary[0].rules & rule) == rule);
}

static void settings(void) {
    AQSettings s = AQDefaults();
    assert(AQValid(&s) && s.enabled == 0 && s.single != 0 && s.holdMs == 80);
    for (size_t i = 0; i < AQSettingsCount; ++i) {
        const AQSetting *item = &AQSettingsTable[i];
        assert(AQGet(&s, item) == item->initial);
        assert(!AQSet(&s, item, NAN) && !AQSet(&s, item, INFINITY));
        assert(!AQSet(&s, item, item->low - 1) && !AQSet(&s, item, item->high + 1));
        for (size_t j = 0; j < i; ++j) assert(strcmp(AQSettingsTable[j].key, item->key));
    }
    s.tapMs = s.holdMs + 1;
    assert(!AQValid(&s));
    s = AQDefaults();
    assert(AQVersionSupported(16, 0) && AQVersionSupported(17, 0) && AQVersionSupported(18, 2));
    assert(AQVersionSupported(26, 0) && AQVersionSupported(27, 0));
    assert(!AQVersionSupported(15, 7) && !AQVersionSupported(28, 0) && !AQVersionSupported(17, 99));
    const long families[][2] = {{16,7}, {17,7}, {18,7}, {26,6}, {27,3}};
    for (size_t i = 0; i < LEN(families); ++i) {
        long major = families[i][0], last = families[i][1];
        assert(!AQVersionSupported(major, -1));
        for (long minor = 0; minor <= last; ++minor) assert(AQVersionSupported(major, minor));
        assert(!AQVersionSupported(major, last+1));
    }
    for (long major = 19; major < 26; ++major) assert(!AQVersionSupported(major, 0));
    AQShortcut k = {0};
    assert(!AQPress(&k, &s, true, true, 0));
    assert(!AQPress(&k, &s, true, true, 5));
    assert(!AQPress(&k, &s, true, false, 10));
    assert(AQPress(&k, &s, false, true, 1000));
    assert(!AQPress(&k, &s, false, true, 1001));
    assert(!AQPress(&k, &s, false, false, 1002));
    assert(!AQPress(&k, &s, true, true, 2000));
    assert(!AQPress(&k, &s, false, true, 3001));
    k = (AQShortcut){0};
    s.shortcut = 2;
    assert(!AQPress(&k, &s, false, true, 50));
    assert(AQPress(&k, &s, true, true, 160));
    s.shortcut = 0;
    k = (AQShortcut){0};
    assert(!AQPress(&k, &s, true, true, 50) && !AQPress(&k, &s, false, true, 60));
}

static void stockAndTaps(void) {
    AQInit(&e, AQDefaults());
    one(0, AQDown, .5, .5, .001); assert(plan.passthrough);
    one(3, AQUp, .5, .5, 0); assert(plan.passthrough && !AQVisibleCount(&e));
    init();
    one(0, AQDown, .5, .5, 4); invisible();
    one(52, AQUp, .5, .5, 0);
    assert(plan.begin.count == 1 && plan.begin.points[0].phase == AQDown);
    assert(plan.current.count == 1 && plan.current.points[0].phase == AQUp);
    assert(plan.begin.before == 0 && plan.begin.after == 1 && plan.current.after == 0);
    verdict(AQAccepted, AQTap);
    assert(plan.summary[0].majorMean == 4 && plan.summary[0].ms == 52);
    one(500, AQDown, .2, .6, 5); invisible();
    one(515, AQUp, .2, .6, 0); invisible(); verdict(AQRejected, AQPulse);
    one(553, AQDown, .2, .6, 5); invisible();
    one(610, AQUp, .2, .6, 0); invisible(); verdict(AQRejected, AQBlink);
    one(1000, AQDown, .2, .6, 5); invisible();
    one(1045, AQUp, .2, .6, 0); verdict(AQAccepted, AQTap);
    one(1120, AQDown, .2, .6, 5); invisible();
    one(1170, AQUp, .2, .602, 0); verdict(AQAccepted, AQTap | AQRepeat);
    one(1200, AQDown, .2, .6, 5); invisible();
    one(1250, AQUp, .2, .6, 0); invisible(); verdict(AQRejected, AQBlink);
    assert(AQVisibleCount(&e) == 0);
}

static void water(void) {
    init();
    one(1, AQDown, .6, .2, .6);
    one(46, AQUp, .6, .2, 0); invisible(); verdict(AQRejected, AQSmall);
    one(80, AQDown, .3, .1, 21);
    one(185, AQMove, .4, .2, 18); invisible();
    one(195, AQUp, .4, .2, 0); invisible(); verdict(AQRejected, AQLarge);
    one(210, AQDown, .4, .4, 4);
    assert(AQDeadline(&e) == 290);
    AQTick(&e, 290, &plan); invisible();
    AQTick(&e, 395, &plan); invisible();
    one(800, AQUp, .4, .4, 0); invisible(); verdict(AQRejected, AQStill);
    one(835, AQDown, .401, .401, 5);
    one(891, AQUp, .401, .401, 0); invisible(); verdict(AQRejected, AQSite);
    init();
    for (int i = 0; i <= 16; i++) {
        one(i * 10, i ? AQMove : AQDown, .4, .4 + i * .002, 4);
        invisible();
    }
    one(180, AQUp, .4, .436, 0); invisible();
    verdict(AQRejected, AQFlow);
    assert(plan.summary[0].alignment > .99 && fabs(plan.summary[0].speed - .4) < 1.e-6);
    init();
    e.gravity = (AQGravity){-1,0,2};
    for (int i = 0; i <= 15; ++i) {
        one(i * 10, i ? AQMove : AQDown, .7 - i * .003, .4, 4);
        invisible();
    }
    one(160, AQUp, .652, .4, 0); invisible(); verdict(AQRejected, AQFlow);
    init();
    e.gravity = (AQGravity){0,0,2};
    one(1, AQDown, .1, .1, 4);
    one(90, AQMove, .1, .12, 4);
    assert(plan.begin.count == 1);
    one(105, AQUp, .1, .12, 0); verdict(AQAccepted, 0);
    assert(!plan.summary[0].hasGravity);
}

static void gestures(void) {
    init();
    one(0, AQDown, .45, .998, 4);
    one(40, AQMove, .45, .96, 5); invisible();
    one(80, AQMove, .46, .85, 6);
    assert(plan.begin.count == 1 && plan.begin.points[0].y == .998);
    assert(plan.current.points[0].phase == AQMove && plan.current.points[0].y == .85);
    one(120, AQMove, .47, .7, 6); assert(!plan.begin.count && plan.current.count == 1);
    one(140, AQUp, .47, .65, 0); verdict(AQAccepted, AQMotion);
    init();
    one(0, AQDown, .1, .1, 4);
    one(52, AQMove, .105, .1, 4.4);
    AQTick(&e, 80, &plan);
    assert(plan.begin.count == 1 && plan.current.count == 1);
    one(95, AQMove, .105, .1, 29);
    assert(plan.current.count == 1 && plan.current.points[0].phase == AQCancel && !AQVisibleCount(&e));
    one(135, AQMove, .11, .11, 4); invisible();
    one(180, AQUp, .11, .11, 0); invisible(); verdict(AQCancelled, AQLarge);
    init();
    one(0, AQDown, .1, .1, 4);
    one(100, AQMove, .2, .1, 4);
    one(110, AQCancel, .2, .1, 0);
    assert(plan.current.count == 1 && plan.current.points[0].phase == AQCancel);
    verdict(AQCancelled, AQInterrupted);
    one(200, AQDown, .1, .1, 4);
    one(290, AQMove, .2, .1, 4);
    AQTick(&e, 15290, &plan);
    assert(plan.cancel.count == 1 && plan.cancel.points[0].phase == AQCancel);
    verdict(AQCancelled, AQTimeout);
    assert(!isfinite(AQDeadline(&e)));
    one(15295, AQUp, .2, .1, 0); invisible();
    one(15300, AQDown, .1, .1, 4);
    one(15400, AQMove, .2, .1, 4);
    one(15401, AQDown, .5, .2, 4);
    assert(plan.cancel.count == 1 && plan.cancel.points[0].index == 1 && !AQVisibleCount(&e));
    one(15480, AQUp, .5, .2, 0); verdict(AQAccepted, AQTap);
}

static void groups(void) {
    init();
    AQPoint input[] = {point(7, AQDown, .2, .2, 3), point(3, AQDown, .7, .2, 6)};
    sendFrame(0, input, 2); invisible();
    input[0].phase = input[1].phase = AQMove;
    input[0].x += .002; input[1].x += .10;
    sendFrame(80, input, 2);
    assert(plan.begin.count == 1 && plan.begin.points[0].index == 3);
    assert(plan.current.count == 1 && plan.current.points[0].index == 3);
    input[0].phase = input[1].phase = AQUp;
    sendFrame(95, input, 2);
    assert(plan.current.count == 1 && plan.current.points[0].index == 3);
    assert(plan.summaries == 2 && plan.summary[0].rules & AQOtherFinger);
    init();
    e.settings.single = 0;
    input[0].phase = input[1].phase = AQDown;
    sendFrame(0, input, 2);
    input[0].phase = input[1].phase = AQMove;
    input[0].x -= .02; input[1].x -= .02;
    sendFrame(90, input, 2);
    assert(plan.begin.count == 2 && plan.begin.after == 2 && plan.current.count == 2);
    AQSettings s = e.settings;
    s.single = 1;
    AQConfigure(&e, s, 92, &plan);
    assert(plan.cancel.count == 2 && plan.cancel.after == 1 && AQVisibleCount(&e) == 1);
    AQInput c = { .ms = 100, .cancelAll = true };
    assert(AQProcess(&e, &c, &plan));
    assert(plan.cancel.count == 1 && plan.cancel.after == 0);
    init();
    AQPoint burst[] = {point(2, AQDown, .1, .7, 4), point(8, AQDown, .4, .7, 4),
                        point(9, AQDown, .7, .7, 4)};
    sendFrame(10, burst, 1);
    burst[0].phase = AQStationary;
    sendFrame(35, burst, 3);
    for (unsigned i = 0; i < 3; ++i) burst[i].phase = AQUp;
    sendFrame(74, burst, 3); invisible();
    assert(plan.summaries == 3);
    for (unsigned i = 0; i < 3; ++i) assert(plan.summary[i].rules & AQSpray);
    init();
    AQPoint low = point(1, AQDown, .2, .2, 5);
    low.quality = .03; low.density = .04; low.irregularity = 5;
    sendFrame(0, &low, 1);
    low.phase = AQUp; sendFrame(50, &low, 1);
    invisible(); verdict(AQRejected, AQLowQuality | AQLowDensity | AQIrregular);
    char rules[256]; AQRuleNames(plan.summary[0].rules, rules, sizeof rules);
    assert(strstr(rules, "density") && strstr(rules, "quality"));
    char tiny[1]; AQRuleNames(UINT32_MAX, tiny, sizeof tiny); assert(tiny[0] == 0);
}

static bool noReserve(unsigned size, unsigned cancelling) {
    assert(size == 1 || size == 2);
    assert(cancelling == 0);
    return false;
}

static void saturation(void) {
    init();
    e.canAdmit = noReserve;
    one(10, AQDown, .1, .7, 4);
    one(65, AQUp, .1, .7, 0); invisible(); verdict(AQRejected, AQCapacity | AQTap);
    assert(!AQVisibleCount(&e));
    init();
    e.settings.single = 0;
    one(0, AQDown, .5, .99, 5);
    one(90, AQMove, .5, .6, 5);
    assert(plan.begin.count == 1 && AQVisibleCount(&e) == 1);
    e.canAdmit = noReserve;
    AQPoint batch[] = {point(1,AQMove,.5,.55,5), point(2,AQDown,.4,.4,5)};
    sendFrame(100,batch,2);
    assert(!plan.begin.count && plan.current.count == 1);
    batch[0].y = .4; batch[1].phase = AQMove; batch[1].x = .45;
    sendFrame(190,batch,2);
    assert(!plan.begin.count && plan.current.count == 1 && AQVisibleCount(&e) == 1);
    assert(plan.current.points[0].index == 1);
    batch[1].phase = AQUp;
    sendFrame(200,batch,2);
    assert(plan.current.count == 1 && !plan.begin.count);
    verdict(AQRejected,AQCapacity);
    AQInput cancel = {.ms=230,.cancelAll=true};
    assert(AQProcess(&e,&cancel,&plan));
    assert(!AQVisibleCount(&e) && plan.cancel.count == 1 && plan.cancel.points[0].index == 1);
    verdict(AQCancelled,AQInterrupted);
}

static void transitions(void) {
    AQInit(&e, AQDefaults());
    one(0, AQDown, .2, .2, 4);
    assert(AQRecord(&e, AQWater, 15, &plan));
    assert(plan.cancel.count == 1 && plan.cancel.points[0].phase == AQCancel);
    assert(!AQRecord(&e, AQFinger, 16, &plan));
    one(17, AQUp, .2, .2, 0); invisible();
    one(30, AQDown, .2, .2, .5); invisible();
    one(70, AQUp, .2, .2, 0); invisible(); verdict(AQWaterSample, AQSmall);
    one(500, AQDown, .4, .4, 6); invisible();
    one(600, AQMove, .7, .4, 6); invisible();
    assert(AQDeadline(&e) == 15015);
    AQTick(&e, 15015, &plan);
    assert(plan.finished == AQWater && !e.recording);
    verdict(AQWaterSample, AQMotion);
    one(15025, AQMove, .8, .4, 6); invisible();
    one(15035, AQUp, .8, .4, 0); invisible(); assert(!plan.summaries);
    one(15045, AQDown, .8, .4, 6); assert(plan.passthrough);
    one(15100, AQUp, .8, .4, 0); assert(plan.passthrough);
    assert(AQRecord(&e, AQFinger, 15200, &plan));
    AQTick(&e, 30200, &plan);
    assert(!plan.summaries && plan.finished == AQFinger && !e.recording);
    init();
    one(1, AQDown, .4, .1, 4);
    AQSettings disabled = e.settings;
    disabled.enabled = 0;
    AQConfigure(&e, disabled, 25, &plan);
    one(48, AQMove, .5, .1, 4); invisible();
    one(50, AQUp, .5, .1, 0); invisible();
    one(55, AQDown, .1, .1, 5); assert(plan.passthrough);
    AQSettings enabled = disabled; enabled.enabled = 1;
    AQConfigure(&e, enabled, 60, &plan);
    one(75, AQUp, .1, .1, 0);
    assert(!plan.begin.count && plan.current.count == 1 && plan.current.points[0].phase == AQUp);
    one(100, AQDown, .1, .1, 4);
    one(190, AQMove, .2, .1, 4);
    assert(AQVisibleCount(&e) == 1);
    AQConfigure(&e, disabled, 191, &plan);
    one(200, AQUp, .2, .1, 0); assert(plan.passthrough);
    init();
    assert(AQRecord(&e, AQFinger, 30, &plan));
    one(40, AQDown, .1, .2, 5); invisible();
    one(15100, AQUp, .1, .2, 0); invisible();
    assert(!e.recording && plan.finished == AQFinger && plan.summaries == 1);
    assert(plan.summary[0].ms == 14990);
}

static void malformed(void) {
    init();
    one(1, AQDown, .2, .2, 4);
    AQInput f = {.count=2, .ms=2, .anyTouch=true};
    f.points[0] = f.points[1] = point(1, AQMove, .2, .2, 4);
    AQEngine backup = e;
    assert(!AQProcess(&e, &f, &plan) && !memcmp(&backup, &e, sizeof e));
    f.count = AQ_PATHS + 1;
    assert(!AQProcess(&e, &f, &plan));
    f.count = 1; f.ms = 0;
    assert(!AQProcess(&e, &f, &plan));
    f.ms = 5; f.points[0].major = NAN;
    assert(!AQProcess(&e, &f, &plan));
    AQFailOpen(&e, 5, &plan); assert(plan.passthrough);
    one(6, AQMove, .2, .2, 4); assert(plan.passthrough);
    one(10, AQUp, .2, .2, 0); assert(plan.passthrough);
    one(15, AQDown, .5, .2, 4); invisible();
    one(45, AQUp, .5, .2, 0); verdict(AQAccepted, AQTap);
}

static unsigned randomState = 0x9473ac2u;
static unsigned next(unsigned limit) {
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return randomState % limit;
}

static unsigned live;
static void auditPoint(AQPoint p) {
    unsigned bit = 1u << p.index;
    if (p.phase == AQDown) {
        assert(!(live & bit));
        live |= bit;
    } else {
        assert(live & bit);
        if (p.phase == AQCancel || p.phase == AQUp) live &= ~bit;
    }
    ++checks;
}

static void auditOutput(AQOutput *out) {
    if (!out->count) return;
    assert(out->before == (unsigned)__builtin_popcount(live));
    for (unsigned i = 0; i < out->count; i++) auditPoint(out->points[i]);
    assert(out->after == (unsigned)__builtin_popcount(live));
}

static void audit(AQPoint *raw, unsigned count) {
    if (plan.passthrough) {
        for (unsigned i = 0; i < count; i++) auditPoint(raw[i]);
    } else {
        auditOutput(&plan.cancel);
        auditOutput(&plan.begin);
        auditOutput(&plan.current);
    }
    assert(AQVisibleCount(&e) == (unsigned)__builtin_popcount(live));
    if (e.recording) assert(!live);
    if (e.settings.single != 0 && e.settings.enabled != 0) assert(__builtin_popcount(live) <= 1);
}

static void randomStream(void) {
    init();
    live = 0;
    unsigned physical = 0;
    double now = 0;
    for (unsigned step = 0; step < 120000; step++) {
        now += next(30) + 1;
        if (next(160) == 0) {
            AQSettings cfg = e.settings;
            if (next(2)) cfg.enabled = cfg.enabled == 0;
            else cfg.single = cfg.single == 0;
            AQConfigure(&e, cfg, now, &plan); audit(NULL, 0);
        }
        if (next(900) == 0) {
            AQRecord(&e, e.recording ? AQNormal : (next(2) ? AQWater : AQFinger), now, &plan);
            audit(NULL, 0);
        }
        if (AQDeadline(&e) <= now) {
            AQTick(&e, now, &plan);
            audit(NULL, 0);
            assert(AQDeadline(&e) > now);
        }
        AQPoint batch[AQ_PATHS];
        unsigned count = 0;
        for (unsigned i = 0; i < 5; ++i) {
            unsigned bit = 1u << i;
            AQPhase phase = AQMove;
            if (!(physical & bit)) {
                if (next(8)) continue;
                physical |= bit;
                phase = AQDown;
            } else if (next(7) == 0) {
                physical &= ~bit;
                phase = next(10) == 0 ? AQCancel : AQUp;
            }
            batch[count++] = point(i, phase, .1 + .15*i + next(10)/100.0,
                                   .4 + next(10)/100.0, next(10) ? 5 : .6);
        }
        if (count) {
            sendFrame(now, batch, count);
            audit(batch, count);
        }
    }
    AQPoint last[AQ_PATHS]; unsigned n = 0;
    for (unsigned i = 0; i < 5; ++i)
        if (physical & (1u << i)) last[n++] = point(i, AQUp, .1, .1, 0);
    sendFrame(now + 1, last, n); audit(last, n);
    assert(!live);
}

int main(void) {
    settings(); stockAndTaps(); water(); gestures(); groups(); saturation(); transitions(); malformed(); randomStream();
    printf("Engine passed %lu report and lifecycle checks\n", checks);
    return 0;
}
