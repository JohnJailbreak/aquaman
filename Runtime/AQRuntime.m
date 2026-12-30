#import "AQRuntime.h"
#import <objc/runtime.h>
#include <mach/mach_time.h>
#include <math.h>
#include <os/lock.h>
#include <os/log.h>
#include <stdatomic.h>
#include <string.h>

@protocol AQSender <NSObject>
- (BOOL)isBuiltIn;
- (unsigned int)primaryUsagePage;
- (unsigned int)primaryUsage;
- (unsigned long long)senderID;
@end

@protocol AQSystem <NSObject>
- (void)_asyncScheduleWithHIDEventQuue:(dispatch_block_t)block;
@end

// The verified BKHIDSystem implementation in each sampled image ends with
// "mov w0, #1". Suppressed events never enter its processor chain.
static const long long consumed = 1;
static AQEngine engine;
static AQShortcut keys;
static double tickMS, armed = INFINITY, gravityUpdated;
static uint64_t lastSent, currentID, frameSpacing;
static os_unfair_lock stateLock = OS_UNFAIR_LOCK_INIT;
static dispatch_source_t timer, shortcutSignal;
static id<AQSystem> host;
static id source, destination;
static AQOriginal nextIMP;
static SEL entry;
static IMP preHook;
static NSMutableString *startupReport;
static atomic_bool disabled = true;

typedef struct {
    AQShell extra[AQExtraLimit];
    unsigned count;
    bool forward;
    __strong id system, sender, dispatcher;
    SEL cmd;
    AQOriginal call;
} Delivery;

static double nowMS(void) { return (double)mach_absolute_time() * tickMS; }

static bool inspect(Class cls, SEL cmd, const char *signature, NSMutableString *report) {
    Method method = cls ? class_getInstanceMethod(cls, cmd) : NULL;
    const char *code = method ? method_getTypeEncoding(method) : NULL;
    bool ok = code && (!signature || !strcmp(code,signature));
    [report appendFormat:@" %s.%s=%s", cls ? class_getName(cls) : "missing-class",
     sel_getName(cmd), ok ? "ok" : (method ? "ABI-mismatch" : "missing")];
    return ok;
}

static Class lookup(const char *name, NSMutableString *report) {
    Class cls = objc_lookUpClass(name);
    if (!cls) [report appendFormat:@" %s=missing",name];
    return cls;
}

static bool preflight(NSMutableString *report) {
    NSOperatingSystemVersion v = NSProcessInfo.processInfo.operatingSystemVersion;
    [report appendFormat:@"Aquaman iOS=%ld.%ld.%ld", (long)v.majorVersion,
     (long)v.minorVersion,(long)v.patchVersion];
    bool supported = AQVersionSupported(v.majorVersion, v.minorVersion);
    if (!supported) [report appendString:@" unsupported-OS"];
    const char *encoding = "q40@0:8N^^{__IOHIDEvent}16@24@32";
    entry = sel_registerName("processEvent:sender:dispatcher:");
    Class system = lookup("BKHIDSystem", report);
    Class primary = lookup("BKHIDPrimaryEventProcessor", report);
    Class direct = lookup("BKHIDDirectTouchEventProcessor", report);
    Class service = lookup("BKIOHIDService", report);
    bool valid = inspect(system, entry, encoding, report);
    valid &= inspect(primary, entry, encoding, report);
    valid &= inspect(direct, entry, encoding, report);
    valid &= inspect(direct, sel_registerName("_handleDirectTouchEvent:service:"),
                     "v32@0:8^{__IOHIDEvent=}16@24", report);
    valid &= inspect(system, @selector(_asyncScheduleWithHIDEventQuue:), "v24@0:8@?16", report);
    valid &= inspect(service, @selector(isBuiltIn), "B16@0:8", report);
    valid &= inspect(service, @selector(primaryUsagePage), "I16@0:8", report);
    valid &= inspect(service, @selector(primaryUsage), "I16@0:8", report);
    valid &= inspect(service, @selector(senderID), "Q16@0:8", report);
    if (!supported || !valid) return false;
    preHook = class_getMethodImplementation(system, entry);
    return preHook && AQResolveIO(report);
}

static bool canAdmit(unsigned count, unsigned cancelling) {
    bool ready = AQReserveReady(count, cancelling);
    if (!ready) AQReportFault(AQThrottled);
    return ready;
}

bool AQStartup(void) {
    NSMutableString *report = startupReport = [NSMutableString string];
    bool ready = false;
    @try {
        mach_timebase_info_data_t timebase;
        if (mach_timebase_info(&timebase) == KERN_SUCCESS && timebase.denom && timebase.numer) {
            tickMS = (double)timebase.numer / timebase.denom / 1000000.0;
            frameSpacing = (uint64_t)fmax(1, 8.0 / tickMS);
            ready = preflight(report);
        }
        AQInit(&engine, ready ? AQReadSettings() : AQDefaults());
        engine.canAdmit = canAdmit;
    } @catch (NSException *exception) {
        ready = false;
        [report appendFormat:@" startup-exception=%@",exception.name];
    }
    return ready;
}

// Commands and timer expirations use the same scheduler BackBoard uses for
// buffer reevaluations. No calling a raw event dispatcher from a worker thread.
static void emergencyStop(void);
static void onHID(dispatch_block_t work) {
    os_unfair_lock_lock(&stateLock);
    id<AQSystem> h = host;
    os_unfair_lock_unlock(&stateLock);
    @try {
        if (h) [h _asyncScheduleWithHIDEventQuue:work];
        else dispatch_async(dispatch_get_main_queue(), work);
    } @catch (NSException *exception) { (void)exception; emergencyStop(); }
}

static void armTimer(void) {
    double due = AQDeadline(&engine);
    // Waking once at an old, earlier deadline is cheaper than rearming on every move.
    if (!timer || (isfinite(due) && armed <= due) || due == armed) return;
    armed = due;
    dispatch_time_t start = isfinite(due) ? dispatch_time(DISPATCH_TIME_NOW,
        (int64_t)(fmin(120000, fmax(0, due - nowMS())) * NSEC_PER_MSEC)) : DISPATCH_TIME_FOREVER;
    dispatch_source_set_timer(timer, start, DISPATCH_TIME_FOREVER, NSEC_PER_MSEC);
}

static void releaseExtra(Delivery *d) {
    for (unsigned i = 0; i < d->count; i++) AQReleaseShell(&d->extra[i]);
    d->count = 0;
}

static bool addExtra(Delivery *d, const AQOutput *out, uint64_t ts) {
    if (!out->count) return true;
    if (d->count >= AQExtraLimit || !d->call || !d->sender || !d->system) return false;
    AQShell *shell = &d->extra[d->count];
    if (!AQTakeShell(out->count, shell)) return false;
    ++d->count;
    return AQPopulate(&AQSystemHID, shell, out, currentID, ts);
}

// The native hand remains untouched until every extra frame is available.
// Reserve distinct timestamps immediately before the physical report.
static bool prepare(AQPlan *plan, Delivery *d, const AQRaw *raw, uint64_t ts) {
    d->call = nextIMP;
    d->system = host;
    d->sender = source;
    d->dispatcher = destination;
    d->cmd = entry;
    d->forward = raw && (plan->passthrough || plan->current.count);
    if (plan->passthrough) {
        lastSent = ts;
        return true;
    }
    AQTimes times;
    if (!AQSequence(plan, ts, lastSent, frameSpacing, &times)) return false;
    AQBatch extras = AQExtras(plan, &times, raw != NULL);
    for (unsigned i = 0; i < extras.count; ++i)
        if (!addExtra(d, extras.items[i].frame, extras.items[i].timestamp)) return false;
    if (raw) {
        if (plan->current.count && !AQRewrite(&AQSystemHID, raw, &plan->current)) return false;
        if (plan->current.count && ts < times.current) {
            AQSystemHID.setTime(raw->hand, times.current);
            for (unsigned i = 0; i < raw->input.count; i++) {
                for (unsigned j = 0; j < plan->current.count; j++)
                    if (raw->input.points[i].index == plan->current.points[j].index)
                        AQSystemHID.setTime(raw->child[i], times.current);
            }
        }
    }
    lastSent = times.last;
    return true;
}

static void deliverExtra(Delivery *d) {
    @try {
        for (unsigned i = 0; i < d->count; ++i) {
            AQEvent ev = d->extra[i].hand;
            d->call(d->system, d->cmd, &ev, d->sender, d->dispatcher);
        }
    } @finally { releaseExtra(d); }
}

static void emergencyStop(void) {
    atomic_store_explicit(&disabled, true, memory_order_relaxed);
    AQReportFault(AQException);
}

typedef enum { Apply, Record, Tick } Command;
static void control(Command command, AQSettings settings, AQLabel label, NSString *identifier) {
    if (atomic_load_explicit(&disabled, memory_order_relaxed)) return;
    AQPlan plan;
    Delivery d = {0};
    os_unfair_lock_lock(&stateLock);
    @try {
        double now = nowMS();
        bool changed = false;
        switch (command) {
            case Apply:
                changed = engine.settings.enabled != settings.enabled;
                if (engine.settings.shortcut != settings.shortcut) keys = (AQShortcut){0};
                AQConfigure(&engine, settings, now, &plan);
                break;
            case Record:
                if (!AQRecord(&engine, label, now, &plan)) { AQReportFault(AQRejectedRequest); return; }
                break;
            case Tick:
                armed = INFINITY;
                AQTick(&engine, now, &plan);
                break;
        }
        if (!prepare(&plan, &d, NULL, mach_absolute_time())) {
            releaseExtra(&d);
            AQReportFault(AQNoReserve);
            AQFailOpen(&engine, now, &plan);
        }
        AQReportPlan(&plan, engine.settings.debug != 0);
        if (command == Record && label && engine.recording == label) AQReportStart(label, identifier);
        if (changed) AQReportMode(engine.settings.enabled != 0);
        armTimer();
    } @catch (NSException *exception) {
        (void)exception;
        releaseExtra(&d);
        emergencyStop();
    } @finally {
        os_unfair_lock_unlock(&stateLock);
    }
    @try { deliverExtra(&d); }
    @catch (NSException *exception) { (void)exception; emergencyStop(); }
}

static void reload(void) {
    AQSettings cfg = AQReadSettings();
    onHID(^{ control(Apply, cfg, AQNormal, nil); });
}

static void shortcut(void) {
    os_unfair_lock_lock(&stateLock);
    bool recording = engine.recording != AQNormal;
    AQSettings cfg = engine.settings;
    os_unfair_lock_unlock(&stateLock);
    if (recording) {
        onHID(^{ control(Record, (AQSettings){0}, AQNormal, nil); });
        cfg.enabled = 0;
    } else {
        cfg.enabled = cfg.enabled == 0;
    }
    if (!AQSaveSettings(cfg)) {
        AQReportFault(AQSettingsError);
        // Even if preferences are read-only the shortcut must be able to get out.
        onHID(^{ control(Apply, cfg, AQNormal, nil); });
    }
}

static void requestRecording(void) {
    static NSString *previous;
    NSDictionary *request = AQRead(AQRequestDomain);
    NSString *identifier = request[@"id"];
    NSNumber *label = request[@"label"], *sent = request[@"sent"];
    if (![identifier isKindOfClass:NSString.class] || identifier.length != 36 ||
        ![[NSUUID alloc] initWithUUIDString:identifier] || [identifier isEqualToString:previous] ||
        ![label isKindOfClass:NSNumber.class] || ![sent isKindOfClass:NSNumber.class] ||
        !isfinite(sent.doubleValue) || fabs(NSDate.date.timeIntervalSince1970 - sent.doubleValue) > 3 ||
        (label.integerValue != AQWater && label.integerValue != AQFinger)) {
        AQReportFault(AQRejectedRequest);
        return;
    }
    previous = [identifier copy];
    AQLabel choice = (AQLabel)label.integerValue;
    onHID(^{ control(Record, (AQSettings){0}, choice, identifier); });
}

void AQListen(bool initialized) {
    bool installed = initialized && preHook &&
        preHook != class_getMethodImplementation(objc_lookUpClass("BKHIDSystem"),entry);
    if (!startupReport) startupReport = [@"Aquaman startup failed" mutableCopy];
    [startupReport appendString:installed ? @" hook=installed" : @" hook=inactive"];
    dispatch_queue_t work = dispatch_queue_create(AQ_DOMAIN ".control", DISPATCH_QUEUE_SERIAL);
    dispatch_queue_t clock = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0);
    if (installed) {
        timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, clock);
        shortcutSignal = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, work);
        if (!timer || !shortcutSignal) {
            installed = false;
            [startupReport appendString:@" control-sources=failed"];
        }
    }
    [startupReport appendString:installed ? @" routing=ready" : @" routing=stock"];
    AQDiagnosticsStart([startupReport copy], installed, engine.settings.enabled != 0);
    startupReport = nil;
    if (!installed) return;
    dispatch_source_set_timer(timer, DISPATCH_TIME_FOREVER, DISPATCH_TIME_FOREVER, 0);
    dispatch_source_set_event_handler(timer, ^{
        onHID(^{ control(Tick, (AQSettings){0}, AQNormal, nil); });
    });
    dispatch_resume(timer);
    dispatch_source_set_event_handler(shortcutSignal, ^{ shortcut(); });
    dispatch_resume(shortcutSignal);
    int token;
    notify_register_dispatch(AQ_CHANGED, &token, work, ^(int t) { (void)t; reload(); });
    notify_register_dispatch(AQ_RECORD, &token, work, ^(int t) { (void)t; requestRecording(); });
    notify_register_dispatch(AQ_GRAVITY, &token, work, ^(int t) {
        uint64_t value = 0;
        if (notify_get_state(t, &value) != NOTIFY_STATUS_OK) return;
        AQGravity g = AQGravityFromWord(value);
        if (g.aspect < 1 || g.aspect > 4 || fabs(g.x) > 1 || fabs(g.y) > 1) return;
        os_unfair_lock_lock(&stateLock);
        engine.gravity = g;
        gravityUpdated = nowMS();
        os_unfair_lock_unlock(&stateLock);
    });
    atomic_store_explicit(&disabled, false, memory_order_release);
}

static bool isScreen(id<AQSender> sender) {
    if (![sender respondsToSelector:@selector(isBuiltIn)] || ![sender isBuiltIn] ||
        ![sender respondsToSelector:@selector(primaryUsagePage)] ||
        ![sender respondsToSelector:@selector(primaryUsage)] ||
        ![sender respondsToSelector:@selector(senderID)]) return false;
    if ([sender primaryUsagePage] != kHIDPage_Digitizer) return false;
    unsigned usage = [sender primaryUsage];
    return usage == kHIDUsage_Dig_TouchScreen || usage == kHIDUsage_Dig_Digitizer;
}

static bool routeLocked(id system, AQEvent event, id<AQSender> sender, id dispatcher,
                        AQOriginal original, Delivery *d) {
    AQRaw raw;
    AQPlan plan;
    uint64_t stamp = AQSystemHID.timestamp(event);
    double ms = (double)stamp * tickMS;
    AQReadResult read = AQDecode(&AQSystemHID, event, ms, &raw);
    if (read == AQUnrelated) return false;
    uint64_t senderID = AQSystemHID.senderID(event);
    if (!senderID) senderID = [sender senderID];
    if (!senderID || (currentID && senderID != currentID && AQVisibleCount(&engine))) {
        AQReportFault(AQWrongSource);
        return false;
    }
    if (!host) host = system;
    if (source != sender) source = sender;
    if (destination != dispatcher) destination = dispatcher;
    currentID = senderID;
    nextIMP = original;
    if (ms - gravityUpdated > 2000) engine.gravity.x = engine.gravity.y = 0;
    if (!stamp || read == AQMalformed || !AQProcess(&engine, &raw.input, &plan)) {
        AQReportFault(stamp ? AQBadReport : AQLateClock);
        AQFailOpen(&engine, nowMS(), &plan);
    } else {
        AQReportScreen();
        if (!prepare(&plan, d, &raw, stamp)) {
            releaseExtra(d);
            AQReportFault(AQNoReserve);
            AQFailOpen(&engine, ms, &plan);
        }
    }
    if (plan.passthrough) d->forward = true;
    AQReportPlan(&plan, engine.settings.debug != 0);
    armTimer();
    return true;
}

long long AQRoute(id system, SEL selector, AQEvent *reference, id sender, id dispatcher, AQOriginal original) {
    if (atomic_load_explicit(&disabled, memory_order_acquire))
        return original(system, selector, reference, sender, dispatcher);
    Delivery d = {0};
    bool routed = false;
    @try {
        AQEvent event = reference ? *reference : NULL;
        if (!AQIOValid(event)) {
            AQReportFault(AQBadReport);
        } else {
            uint32_t type = AQSystemHID.type(event);
            if (type == kIOHIDEventTypeKeyboard) {
                bool up, pressed;
                if (shortcutSignal && AQVolume(&AQSystemHID, event, &up, &pressed) &&
                    [sender respondsToSelector:@selector(isBuiltIn)] && [(id<AQSender>)sender isBuiltIn]) {
                    os_unfair_lock_lock(&stateLock);
                    bool fire = AQPress(&keys, &engine.settings, up, pressed, nowMS());
                    os_unfair_lock_unlock(&stateLock);
                    if (fire) dispatch_source_merge_data(shortcutSignal, 1);
                }
            } else if (type == kIOHIDEventTypeDigitizer && isScreen(sender)) {
                os_unfair_lock_lock(&stateLock);
                @try { routed = routeLocked(system, event, sender, dispatcher, original, &d); }
                @finally { os_unfair_lock_unlock(&stateLock); }
            }
        }
        if (routed && d.count) deliverExtra(&d);
    } @catch (NSException *exception) {
        (void)exception;
        releaseExtra(&d);
        emergencyStop();
        routed = false;
    }
    if (!routed || d.forward) return original(system, selector, reference, sender, dispatcher);
    return consumed;
}
