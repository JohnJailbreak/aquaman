#include "AQHID.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define D(x) kIOHIDEventFieldDigitizer##x
#define M(x) kIOHIDDigitizerEvent##x
#define P(x) kIOHIDEventPhase##x

struct __IOHIDEvent {
    double values[32];
    uint32_t type;
    uint16_t phase;
    uint64_t time, sender;
    int count;
    AQEvent children[16];
};

static uint32_t type(AQEvent e) { return e->type; }
static unsigned idx(AQEvent e, uint32_t f) {
    assert((f >> 16) == e->type);
    assert((f & 0xffff) < 32);
    return f & 0xffff;
}
static double getF(AQEvent e, uint32_t f) { return e->values[idx(e,f)]; }
static intptr_t get(AQEvent e, uint32_t f) { return (intptr_t)getF(e, f); }
static void setF(AQEvent e, uint32_t f, double v) { e->values[idx(e,f)] = v; }
static void set(AQEvent e, uint32_t f, intptr_t v) { setF(e, f, (double)v); }
static uint64_t stamp(AQEvent e) { return e->time; }
static void setStamp(AQEvent e, uint64_t time) { e->time = time; }
static uint64_t sender(AQEvent e) { return e->sender; }
static void setSender(AQEvent e, uint64_t id) { e->sender = id; }
static uint16_t phase(AQEvent e) { return e->phase; }
static void setPhase(AQEvent e, uint16_t p) { e->phase = p; }
static int children(AQEvent e, AQEvent *array, unsigned max) {
    if (e->count < 0 || e->count > 16 || (unsigned)e->count > max) return -1;
    memcpy(array, e->children, sizeof(*array) * (size_t)e->count);
    return e->count;
}
static void removeChild(AQEvent h, AQEvent c, uint32_t options) {
    assert(!options);
    for (int i = 0; i < h->count; i++) {
        if (h->children[i] != c) continue;
        for (++i; i < h->count; i++) h->children[i-1] = h->children[i];
        --h->count; return;
    }
    assert(0);
}

static const AQHID api = {
    type, get, getF, set, setF, stamp, setStamp, sender, setSender, phase, setPhase, removeChild, children
};

typedef struct { struct __IOHIDEvent hand, child[16]; AQShell shell; } TestHand;
static void build(TestHand *t, unsigned n) {
    *t = (TestHand){0};
    t->hand.type = kIOHIDEventTypeDigitizer;
    set(&t->hand, D(Type), kIOHIDDigitizerTransducerTypeHand);
    set(&t->hand, D(Collection), 1);
    t->hand.count = (int)n;
    t->shell.hand = &t->hand;
    t->shell.count = n;
    for (unsigned i = 0; i < n; ++i) {
        AQEvent c = &t->child[i];
        t->hand.children[i] = c;
        if (i < AQ_PATHS) t->shell.child[i] = c;
        c->type = kIOHIDEventTypeDigitizer;
        set(c, D(Type), kIOHIDDigitizerTransducerTypeFinger);
        set(c, D(Index), i + 1);
        set(c, D(Identity), i + 10);
        set(c, D(Touch), 1);
        set(c, D(Range), 1);
        set(c, D(EventMask), M(Range) | M(Touch) | M(Identity));
        setF(c, D(X), .4); setF(c, D(Y), .8);
        setF(c, D(MajorRadius), 5); setF(c, D(MinorRadius), 3.3);
    }
}
static void mixed(void) {
    TestHand t, copy;
    AQRaw raw;
    AQEngine engine;
    AQSettings cfg = AQDefaults(); cfg.enabled = 1;
    AQInit(&engine, cfg);
    AQPlan plan;
    for (int i = 0; i < 2; ++i) {
        build(&t, 2);
        setF(t.shell.child[0], D(MajorRadius), .55);
        setF(t.shell.child[0], D(MinorRadius), .45);
        setF(t.shell.child[0], D(Y), .999);
        set(t.shell.child[0], D(EventMask), M(FromEdgeFlat) | (i ? M(Position) : M(Touch)));
        set(t.shell.hand, D(EventMask), M(FromEdgeFlat) | M(Touch));
        if (i) {
            set(t.shell.child[1], D(EventMask), M(Position));
            setF(t.shell.child[1], D(Y), .7);
        }
        assert(AQDecode(&api, &t.hand, i * 90, &raw) == AQScreen);
        assert(AQProcess(&engine, &raw.input, &plan));
        if (!i) assert(!plan.current.count && !plan.begin.count);
    }
    assert(plan.begin.count == 1 && plan.current.count == 1);
    build(&copy, 1);
    assert(AQPopulate(&api, &copy.shell, &plan.begin, 713, 589));
    assert(get(copy.shell.child[0], D(Index)) == 2 && get(copy.shell.child[0], D(Identity)) == 11);
    assert(copy.child[0].sender == 713 && copy.hand.sender == 713 && copy.hand.time == 589);
    assert(getF(copy.shell.child[0], D(MinorRadius)) == 3.3);
    assert(copy.child[0].phase == P(Began) && copy.hand.phase == P(Began));
    assert(getF(&copy.hand, D(Y)) == .8);
    assert((get(&copy.hand, D(ChildEventMask)) & M(Touch)) && (get(&copy.hand, D(EventMask)) & M(Touch)));
    assert(AQRewrite(&api, &raw, &plan.current));
    assert(t.hand.count == 1 && t.hand.children[0] == &t.child[1]);
    assert(!(get(&t.hand, D(EventMask)) & M(FromEdgeFlat)));
    assert(!(get(&t.hand, D(ChildEventMask)) & M(FromEdgeFlat)));
    assert(getF(&t.hand, D(Y)) == .7 && get(&t.hand, D(Touch)));
    assert(t.hand.phase == P(Changed) && !(get(&t.hand, D(EventMask)) & M(Touch)));
    assert(AQDecode(&api, &t.hand, 120, &raw) == AQScreen);
    raw.input.points[0].major = 22;
    assert(AQProcess(&engine, &raw.input, &plan));
    assert(AQRewrite(&api, &raw, &plan.current));
    assert(t.hand.phase == P(Cancelled) && t.child[1].phase == P(Cancelled));
    assert(!get(&t.hand, D(Touch)) && !get(t.hand.children[0], D(Range)));
    assert(get(&t.hand, D(EventMask)) & M(Cancel));
    assert(get(t.hand.children[0], D(EventMask)) & M(Cancel));
}

static void sequence(void) {
    AQPlan p = {0};
    AQTimes t;
    assert(AQSequence(&p, 10, 5, 8, &t) && t.last == 5);
    p.begin.count = p.current.count = 1;
    assert(AQSequence(&p, 100, 40, 8, &t) && t.begin == 92 && t.current == 100);
    p.cancel.count = 1;
    assert(AQSequence(&p, 100, 90, 8, &t) && t.cancel == 94 && t.begin == 97 && t.current == 100);
    assert(AQSequence(&p, 100, 101, 8, &t) && t.cancel == 102 && t.begin == 103 && t.current == 104);
    assert(!AQSequence(&p, 100, UINT64_MAX - 1, 8, &t));
    assert(!AQSequence(&p, 0, 1, 1, &t));
}

static void emptyLift(void) {
    AQSettings cfg = AQDefaults(); cfg.enabled = 1;
    AQEngine engine;
    AQInit(&engine, cfg);
    TestHand t;
    AQRaw raw;
    AQPlan plan;
    for (unsigned run = 0; run < 2; ++run) {
        build(&t, 1);
        double start = run * 1000;
        assert(AQDecode(&api, &t.hand, start, &raw) == AQScreen);
        assert(AQProcess(&engine, &raw.input, &plan));
        AQEvent c = &t.child[0];
        set(c, D(Touch), 0); set(c, D(Range), 0);
        set(c, D(Identity), 0);
        setF(c, D(X), 0); setF(c, D(Y), 0);
        setF(c, D(MajorRadius), 0); setF(c, D(MinorRadius), 0);
        if (run) set(c, D(EventMask), M(Touch) | M(Position));
        assert(AQDecode(&api, &t.hand, start + (run ? 900 : 60), &raw) == AQScreen);
        assert(raw.input.points[0].missingPosition);
        assert(AQProcess(&engine, &raw.input, &plan));
        assert(plan.summaries == 1 && plan.summary[0].path == 0);
        if (run) {
            assert(!plan.begin.count && !plan.current.count && (plan.summary[0].rules & AQStill));
        } else {
            assert(plan.begin.count && plan.current.count);
            assert(AQRewrite(&api, &raw, &plan.current));
            assert(get(c,D(Identity)) == 10 && plan.begin.points[0].identity == 10);
            assert(getF(c,D(X)) == .4 && getF(c,D(Y)) == .8 && phase(c) == P(Ended));
        }
    }
}

static void partialCancel(void) {
    TestHand t;
    build(&t, 2);
    AQOutput frame = {.count=2, .before=2, .after=1};
    frame.points[0] = (AQPoint){.index=7, .identity=53, .phase=AQCancel, .x=.3, .y=.99};
    frame.points[1] = (AQPoint){.index=9, .identity=54, .phase=AQStationary, .x=.1, .y=.3};
    assert(AQPopulate(&api, &t.shell, &frame, 2, 3));
    assert(get(&t.hand, D(ChildEventMask)) & M(Cancel));
    assert(!(get(&t.hand, D(EventMask)) & M(Cancel)));
    assert(t.hand.phase == P(Changed) && getF(&t.hand,D(Y)) == .3);
    assert(get(&t.hand, D(Touch)) && !get(&t.child[0], D(Touch)) && get(&t.child[1], D(Touch)));
    AQRaw raw;
    assert(AQDecode(&api, &t.hand, 20, &raw) == AQScreen);
    assert(!raw.input.cancelAll && raw.input.points[0].phase == AQCancel);
    assert(raw.input.points[1].phase == AQStationary);
    frame.points[0].index = 99;
    TestHand unmodified = t;
    assert(!AQRewrite(&api, &raw, &frame));
    assert(!memcmp(&unmodified, &t, sizeof t));
}

static void cases(void) {
    TestHand t;
    AQRaw raw;
    build(&t, 13);
    assert(AQDecode(&api, &t.hand, 0, &raw) == AQMalformed);
    build(&t, 1);
    assert(AQDecode(&api, NULL, 0, &raw) == AQMalformed);
    t.hand.children[0] = NULL;
    assert(AQDecode(&api, &t.hand, 0, &raw) == AQMalformed);
    t.hand.children[0] = &t.hand;
    assert(AQDecode(&api, &t.hand, 0, &raw) == AQMalformed);
    build(&t, 1);
    set(&t.child[0], D(Type), 0);
    assert(AQDecode(&api, &t.hand, 0, &raw) == AQUnrelated);
    build(&t, 0);
    set(&t.hand, D(EventMask), M(Cancel));
    assert(AQDecode(&api, &t.hand, 0, &raw) == AQScreen && raw.input.cancelAll);
    t.hand.type = kIOHIDEventTypeKeyboard;
    bool up, pressed;
    set(&t.hand, kIOHIDEventFieldKeyboardUsagePage, kHIDPage_Consumer);
    set(&t.hand, kIOHIDEventFieldKeyboardUsage, kHIDUsage_Csmr_VolumeIncrement);
    set(&t.hand, kIOHIDEventFieldKeyboardDown, 1);
    assert(AQVolume(&api, &t.hand, &up, &pressed) && up && pressed);
    set(&t.hand, kIOHIDEventFieldKeyboardUsage, kHIDUsage_Csmr_VolumeDecrement);
    set(&t.hand, kIOHIDEventFieldKeyboardDown, 0);
    assert(AQVolume(&api, &t.hand, &up, &pressed) && !up && !pressed);
    set(&t.hand, kIOHIDEventFieldKeyboardUsage, 0);
    assert(!AQVolume(&api, &t.hand, &up, &pressed));
}

int main(void) {
    mixed(); sequence(); emptyLift(); partialCancel(); cases();
    puts("HID round trips, masking, cancellation and malformed collections passed");
    return 0;
}
