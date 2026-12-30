#include "AQDisplay.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static AQEngine engine;
static AQPlan plan;

static void start(bool enabled, bool show) {
    AQSettings cfg = AQDefaults();
    assert(cfg.overlay == 0 && cfg.debug == 0);
    cfg.enabled = enabled;
    cfg.overlay = show;
    AQInit(&engine, cfg);
}

static void point(double time, AQPhase phase, double x, double size) {
    AQInput f = {.ms = time, .count = 1, .anyTouch = phase != AQUp && phase != AQCancel,
        .points = {{.index = 2, .identity = 17, .phase = phase, .x = x, .y = .66,
                    .major = size, .minor = size * .75}}};
    assert(AQProcess(&engine, &f, &plan));
}

static AQDisplay sample(double since, double now) {
    unsigned char saved[sizeof engine];
    memcpy(saved, &engine, sizeof engine);
    AQDisplay out;
    memset(&out, 0xff, sizeof out);
    AQSampleDisplay(&engine, since, now, &out);
    assert(memcmp(saved,&engine,sizeof engine) == 0);
    return out;
}

static void blank(AQDisplay display) {
    for (unsigned i = 0; i < AQ_PATHS; i++) {
        AQDot p = display.dots[i];
        assert(!p.color && p.x == 0 && p.y == 0);
    }
}

static void paths(void) {
    start(false, true);
    point(10, AQDown, .30, 5);
    assert(plan.passthrough);
    blank(sample(0,15));
    point(25, AQUp, .30, 0);
    blank(sample(0,25));

    start(true, false);
    point(10, AQDown, .30, 5);
    point(110, AQMove, .40, 5);
    assert(plan.begin.count == 1);
    blank(sample(0,115)); // Filtering with no overlay.
    engine.settings.overlay = 1;
    blank(sample(113,115)); // No contact that started before this viewing session.
    AQDisplay out = sample(5,115);
    assert(out.dots[0].color == AQGreen && out.dots[0].x == .40 && out.dots[0].y == .66);
    point(140, AQMove, .51, 30);
    assert(plan.current.count == 1 && plan.current.points[0].phase == AQCancel);
    out = sample(5,145);
    assert(out.dots[0].color == AQRed && out.dots[0].x == .51);
    point(150, AQUp, .53, 0);
    assert(sample(5,151).dots[0].color == AQRed);
    blank(sample(5,151 + AQ_DISPLAY_HOLD_MS));

    start(true, true);
    point(10, AQDown, .26, 4);
    blank(sample(1,36)); // Undecided.
    point(60, AQUp, .26, 0);
    assert(plan.begin.count == 1 && plan.current.count == 1);
    assert(sample(1,80).dots[0].color == AQGreen);
    blank(sample(70,80));
    blank(sample(1,61 + AQ_DISPLAY_HOLD_MS));
    point(280, AQDown, .91, .45); // Slot reuse hides the earlier tap.
    blank(sample(1,281));
    point(289, AQUp, .91, 0);
    assert(sample(1,300).dots[0].color == AQRed);
    engine.settings.enabled = 0;
    blank(sample(1,305));

    start(true, true);
    point(10, AQDown, .78, 4);
    AQTick(&engine,220,&plan);
    assert(sample(1,223).dots[0].color == AQRed); // Stationary drop.
    assert(AQRecord(&engine,AQFinger,225,&plan));
    point(227,AQUp,.78,0);
    point(250,AQDown,.33,4);
    point(301,AQUp,.33,0);
    blank(sample(1,305));
    assert(AQRecord(&engine,AQNormal,310,&plan));
    blank(sample(1,315)); // No labeled contact after recording.
    point(320,AQDown,.42,5);
    point(430,AQMove,.56,5);
    assert(sample(1,431).dots[0].color == AQGreen);
    AQFailOpen(&engine,440,&plan);
    blank(sample(1,442));
}

static void transport(void) {
    const uint64_t time = (UINT64_C(1) << 36) + 71;
    AQDisplay input = {0}, output = {0};
    AQDisplayFrame empty = AQPackDisplay(&input,time);
    assert(AQUnpackDisplay(&empty,1,time,&output));
    blank(output);
    for (unsigned i = 0; i < AQ_PATHS; ++i)
        input.dots[i] = (AQDot){(double)i/(AQ_PATHS-1),.975,(i%2) ? AQRed : AQGreen};
    AQDisplayFrame full = AQPackDisplay(&input, time);
    assert(AQUnpackDisplay(&full,time,time + AQDisplayFreshMS,&output));
    for (unsigned i = 0; i < AQ_PATHS; ++i) {
        assert(output.dots[i].color == input.dots[i].color);
        assert(fabs(output.dots[i].x - input.dots[i].x) < .001);
        assert(fabs(output.dots[i].y - input.dots[i].y) < .0005);
    }
    assert(!AQUnpackDisplay(&full,time+1,time+2,&output));
    blank(output);
    assert(!AQUnpackDisplay(&full,1,time-1,&output));
    assert(!AQUnpackDisplay(&full,1,time+AQDisplayFreshMS+1,&output));
    for (unsigned i = 0; i < AQDisplayPairs; ++i) {
        AQDisplayFrame torn = full;
        torn.pairs[i] = AQPackDisplay(&input,time+1).pairs[i];
        assert(!AQUnpackDisplay(&torn,1,time+2,&output));
        blank(output);
        torn.pairs[i] = 0;
        assert(!AQUnpackDisplay(&torn,1,time+2,&output));
        torn = full;
        torn.header ^= UINT64_C(1) << i;
        assert(!AQUnpackDisplay(&torn,1,time+2,&output));
    }
    AQDisplayFrame malformed = full;
    malformed.pairs[0] |= UINT64_C(3) << 19;
    assert(!AQUnpackDisplay(&malformed,1,time,&output));
    blank(output);
    input = (AQDisplay){.dots={{NAN,.2,AQRed},{-.1,1.2,AQGreen},{0,INFINITY,AQRed}}};
    AQDisplayFrame edge = AQPackDisplay(&input,time);
    assert(AQUnpackDisplay(&edge,time,time,&output));
    assert(output.dots[1].color == AQGreen && output.dots[1].x == 0 && output.dots[1].y == 1);
    assert(!output.dots[0].color && !output.dots[2].color);
    assert(!AQPackDisplay(&input,0).header && !AQPackDisplay(&input,UINT64_MAX).header);

    // Every possible occupancy of the physical table, including time-tag wrap.
    for (unsigned bits = 0; bits < (1u << AQ_PATHS); ++bits) {
        uint64_t stamp = (UINT64_C(1) << 22) - 16 + bits;
        for (unsigned i = 0; i < AQ_PATHS; ++i)
            input.dots[i] = (AQDot){.333, .666, (bits & (1u << i)) ? AQRed : AQNoDot};
        AQDisplayFrame frame = AQPackDisplay(&input,stamp);
        assert(AQUnpackDisplay(&frame,1,stamp+35,&output));
        for (unsigned i = 0; i < AQ_PATHS; ++i) assert(output.dots[i].color == input.dots[i].color);
    }
}

int main(void) {
    paths();
    transport();
    puts("Display: verdicts, opt-in, no engine changes, stale and torn frames, 4096 contact masks passed");
    return 0;
}
