#import "AQIO.h"
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <stdatomic.h>

// LP64 signatures match WebKit's PAL/pal/spi/ios/IOKitSPIIOS.h and Apple HIDEvent.m.
AQHID AQSystemHID;
static CFArrayRef (*getChildren)(AQEvent);
static AQEvent (*createHand)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t,
                             uint32_t, double, double, double, double, double,
                             boolean_t, boolean_t, uint32_t);
static AQEvent (*createFinger)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, uint32_t,
                               double, double, double, double, double, boolean_t, boolean_t, uint32_t);
static void (*appendChild)(AQEvent, AQEvent, uint32_t);
static CFTypeID eventType;

bool AQIOValid(AQEvent event) {
    return event && CFGetTypeID(event) == eventType;
}

static int getValidatedChildren(AQEvent event, AQEvent *out, unsigned capacity) {
    CFArrayRef array = getChildren(event);
    if (!array) return 0;
    if (CFGetTypeID(array) != CFArrayGetTypeID()) return -1;
    CFIndex n = CFArrayGetCount(array);
    if (n < 0 || n > (CFIndex)capacity) return -1;
    for (CFIndex i = 0; i < n; i++) {
        AQEvent ev = (AQEvent)CFArrayGetValueAtIndex(array, i);
        if (!AQIOValid(ev)) return -1;
        out[i] = ev;
    }
    return (int)n;
}

void AQReleaseShell(AQShell *s) {
    if (s->hand) CFRelease(s->hand);
    s->hand = NULL;
}

static bool makeShell(AQShell *s, unsigned n) {
    uint64_t ts = mach_absolute_time();
    uint32_t options = kIOHIDEventOptionIsAbsolute | kIOHIDEventOptionIsBuiltIn;
    s->hand = createHand(NULL, ts, kIOHIDDigitizerTransducerTypeHand, 0, 0, 0, 0,
                         0, 0, 0, 0, 0, false, false, options | kIOHIDEventOptionIsCollection);
    if (!s->hand) return false;
    s->count = n;
    for (unsigned i = 0; i < n; i++) {
        AQEvent child = createFinger(NULL, ts, i+1, i+1, 0, 0, 0, 0, 0, 0, false, false, options);
        if (!child) { AQReleaseShell(s); return false; }
        appendChild(s->hand, child, 0);
        s->child[i] = child;
        CFRelease(child); // held by the collection
    }
    return true;
}

static bool selfCheck(void) {
    AQShell test = {0};
    if (!makeShell(&test, 2)) return false;
    eventType = CFGetTypeID(test.hand);
    AQEvent readback[2];
    bool ok = getValidatedChildren(test.hand, readback, 2) == 2 &&
              readback[0] == test.child[0] && readback[1] == test.child[1];
    if (ok) {
        AQOutput out = { .count=2, .after=2 };
        out.points[0] = (AQPoint){.index=2, .identity=5, .phase=AQDown, .x=.25, .y=.75, .major=5, .minor=3};
        out.points[1] = (AQPoint){.index=3, .identity=6, .phase=AQDown, .x=.75, .y=.25, .major=4, .minor=2};
        uint64_t ts = mach_absolute_time();
        AQRaw raw;
        ok = AQPopulate(&AQSystemHID, &test, &out, 42, ts) &&
             AQDecode(&AQSystemHID, test.hand, 0, &raw) == AQScreen && raw.input.count == 2 &&
             raw.input.points[0].index == 2 && raw.input.points[0].identity == 5 &&
             raw.input.points[0].major == 5 && raw.input.points[0].x == .25 &&
             raw.input.points[1].phase == AQDown && AQSystemHID.senderID(test.hand) == 42 &&
             AQSystemHID.timestamp(test.hand) == ts;
        out.count = out.after = 1;
        ok = ok && AQRewrite(&AQSystemHID, &raw, &out) &&
             getValidatedChildren(test.hand, readback, 2) == 1 && readback[0] == test.child[0];
    }
    AQReleaseShell(&test);
    return ok;
}

// Single-use reserves. The downstream process may retain a submitted event.
// A worker creates replacements, leaving no create/copy/append on the HID path.
enum { Empty, Available, InUse };
typedef struct { atomic_uint state; AQShell shell; } Reserve;
static Reserve pool[AQ_PATHS][24];
static dispatch_source_t refill;

static unsigned depth(unsigned n) { return n == 1 ? 24 : n == 2 ? 12 : 5; }

static bool fill(void) {
    for (unsigned n = 1; n <= AQ_PATHS; n++) {
        for (unsigned j = 0; j < depth(n); j++) {
            Reserve *r = &pool[n-1][j];
            if (atomic_load_explicit(&r->state, memory_order_acquire) != Empty) continue;
            if (!makeShell(&r->shell, n)) return false;
            atomic_store_explicit(&r->state, Available, memory_order_release);
        }
    }
    return true;
}

// The caller is the only consumer and holds the input lock. The producer
// can only increase these counts. Preserve a cancellation for each possible
// remaining hand size, even after a cancel + begin + catch-up sequence.
bool AQReserveReady(unsigned count, unsigned cancelling) {
    if (!count || count > AQ_PATHS || cancelling > AQ_PATHS) return false;
    for (unsigned n = 1; n <= count || n <= cancelling; ++n) {
        unsigned needed = AQReserveMinimum(n, count, cancelling);
        for (unsigned j = 0; j < depth(n) && needed; ++j) {
            if (atomic_load_explicit(&pool[n-1][j].state, memory_order_acquire) == Available) --needed;
        }
        if (needed) { dispatch_source_merge_data(refill, 1); return false; }
    }
    return true;
}

bool AQTakeShell(unsigned n, AQShell *s) {
    if (n == 0 || n > AQ_PATHS) return false;
    for (unsigned j = 0; j < depth(n); j++) {
        Reserve *r = &pool[n-1][j];
        unsigned expected = Available;
        if (!atomic_compare_exchange_strong_explicit(&r->state, &expected, InUse,
                                                     memory_order_acquire, memory_order_relaxed)) continue;
        *s = r->shell;
        atomic_store_explicit(&r->state, Empty, memory_order_release);
        dispatch_source_merge_data(refill, 1);
        return true;
    }
    dispatch_source_merge_data(refill, 1);
    return false;
}

bool AQResolveIO(NSMutableString *report) {
    bool ok = true;
#define RESOLVE(var, name) do { \
    var = (__typeof__(var))dlsym(RTLD_DEFAULT, "IOHIDEvent" #name); \
    if (!(var)) { [report appendString:@" missing=IOHIDEvent" #name]; ok = false; } \
} while (0)
    RESOLVE(AQSystemHID.type, GetType);
    RESOLVE(AQSystemHID.get, GetIntegerValue);
    RESOLVE(AQSystemHID.getFloat, GetFloatValue);
    RESOLVE(AQSystemHID.set, SetIntegerValue);
    RESOLVE(AQSystemHID.setFloat, SetFloatValue);
    RESOLVE(AQSystemHID.timestamp, GetTimeStamp);
    RESOLVE(AQSystemHID.setTime, SetTimeStamp);
    RESOLVE(AQSystemHID.senderID, GetSenderID);
    RESOLVE(AQSystemHID.setSenderID, SetSenderID);
    RESOLVE(AQSystemHID.phase, GetPhase);
    RESOLVE(AQSystemHID.setPhase, SetPhase);
    RESOLVE(AQSystemHID.remove, RemoveEvent);
    RESOLVE(getChildren, GetChildren);
    RESOLVE(appendChild, AppendEvent);
    RESOLVE(createHand, CreateDigitizerEvent);
    RESOLVE(createFinger, CreateDigitizerFingerEvent);
#undef RESOLVE
    AQSystemHID.children = getValidatedChildren;
    if (!ok) return false;
    [report appendString:@" IOKit=16/16"];
    if (!selfCheck()) { [report appendString:@" roundTrip=failed"]; return false; }
    [report appendString:@" roundTrip=ok"];
    if (!fill()) { [report appendString:@" reserve=failed"]; return false; }
    dispatch_queue_t queue = dispatch_queue_create("com.johnjailbreak.aquaman.reserve", DISPATCH_QUEUE_SERIAL);
    refill = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, queue);
    if (!refill) return false;
    dispatch_source_set_event_handler(refill, ^{
        @autoreleasepool { (void)fill(); }
    });
    dispatch_resume(refill);
    return true;
}
