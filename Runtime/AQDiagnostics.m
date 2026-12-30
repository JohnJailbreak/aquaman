#import "AQDiagnostics.h"
#include <os/lock.h>
#include <os/log.h>
#include <stdatomic.h>
#include <stdio.h>

typedef enum { Summary, Start, Done, Mode } EntryKind;
typedef struct {
    EntryKind kind;
    bool flag;
    AQLabel label;
    char request[40];
    AQSummary summary;
} Entry;

#define QUEUE_CAP 1024
static Entry entries[QUEUE_CAP];
static unsigned head, tail;
static os_unfair_lock queueLock = OS_UNFAIR_LOCK_INIT;
static dispatch_queue_t worker;
static dispatch_source_t drainSource, faultSource;
static atomic_uint reported;
static atomic_uint_fast64_t screenReports;
static AQCapture capture;
static AQLabel capturing;
static NSMutableDictionary *status;
static BOOL fileDenied;

static void publish(void) {
    status[@"updated"] = @(NSDate.date.timeIntervalSince1970);
    status[@"screenReports"] = @(atomic_load_explicit(&screenReports, memory_order_relaxed));
    if (!AQWrite(AQRuntimeDomain, status))
        os_log_error(OS_LOG_DEFAULT, "Aquaman could not persist backboardd status");
    notify_post(AQ_STATUS);
}

void AQReportPing(void) { publish(); }

// A liveness check only. Publish a count on a status request, never a position.
void AQReportScreen(void) {
    atomic_fetch_add_explicit(&screenReports, 1, memory_order_relaxed);
}

static void logLine(NSString *text) {
    NSString *line = [NSString stringWithFormat:@"%.3f %@\n", NSDate.date.timeIntervalSince1970, text];
    if (!fileDenied && AQAppendLog(line)) return;
    // Some backboardd profiles deny direct writes to mobile's Logs directory.
    // Relay a bounded sequence of summaries to the SpringBoard writer.
    fileDenied = YES;
    static NSMutableArray *pending;
    static uint64_t seq;
    if (!pending) {
        pending = [NSMutableArray array];
        seq = (uint64_t)(NSDate.date.timeIntervalSince1970 * 1000000.0);
    }
    [pending addObject:@{@"seq": @(++seq), @"text": line}];
    if (pending.count > 32) [pending removeObjectAtIndex:0];
    if (AQWrite(@AQ_DOMAIN ".relay", @{@"lines":pending})) notify_post(AQ_LOG_READY);
    else os_log_error(OS_LOG_DEFAULT, "Aquaman could not write diagnostics or relay to SpringBoard");
}

static void contactLog(AQSummary s) {
    char rules[256], line[1024], cosText[32];
    AQRuleNames(s.rules, rules, sizeof rules);
    if (s.hasGravity) snprintf(cosText, sizeof cosText, "%.4f", s.alignment);
    else snprintf(cosText, sizeof cosText, "na");
    snprintf(line, sizeof line,
             "verdict=%s score=%.2f n=%u ms=%.1f major=%.3f/%.3f/%.3f minor=%.3f/%.3f/%.3f "
             "path=%.5f distance=%.5f excursion=%.5f speed=%.4f cv=%.4f straight=%.4f "
             "gravityCos=%s q=%.4f density=%.4f irregularity=%.4f rules=%s",
             AQVerdictName(s.verdict), s.score, s.samples, s.ms, s.majorMin, s.majorMean, s.majorMax,
             s.minorMin, s.minorMean, s.minorMax, s.path, s.distance, s.excursion, s.speed, s.speedCV,
             s.straightness, cosText, s.quality, s.density, s.irregularity, rules);
    logLine(@(line));
}

static void handle(const Entry *entry) {
    switch (entry->kind) {
        case Summary:
            if (entry->flag) contactLog(entry->summary);
            if ((entry->summary.verdict == AQWaterSample && capturing == AQWater) ||
                (entry->summary.verdict == AQFingerSample && capturing == AQFinger))
                AQCollect(&capture, &entry->summary);
            break;
        case Start:
            capturing = entry->label;
            capture.total = capture.count = 0;
            status[@"request"] = @(entry->request);
            status[@"recording"] = @(capturing);
            status[@"until"] = @(NSDate.date.timeIntervalSince1970 + AQ_CAPTURE_MS / 1000);
            status[@"error"] = @"";
            publish();
            break;
        case Done: {
            if (capturing != entry->label) break;
            AQProfile profile = AQProfileFor(&capture, capturing);
            NSString *key = capturing == AQWater ? @"water" : @"finger";
            if (!AQWrite(AQCalibrationDomain, @{key:AQEncodeProfile(profile)}))
                status[@"error"] = @"Calibration could not be saved.";
            logLine([NSString stringWithFormat:@"calibration=%@ contacts=%u stored=%u",
                     key, profile.total, profile.count]);
            capturing = AQNormal;
            status[@"recording"] = @0;
            status[@"until"] = @0;
            publish();
            break;
        }
        case Mode:
            status[@"active"] = @(entry->flag);
            publish();
            notify_post(AQ_FEEDBACK);
            break;
    }
}

static void drain(void) {
    for (;;) {
        os_unfair_lock_lock(&queueLock);
        if (head == tail) { os_unfair_lock_unlock(&queueLock); break; }
        Entry entry = entries[tail];
        tail = (tail + 1) % QUEUE_CAP;
        os_unfair_lock_unlock(&queueLock);
        @autoreleasepool { handle(&entry); }
    }
}

void AQReportFault(AQFault f) {
    if (!faultSource || f >= AQFaultCount) return;
    unsigned bit = 1u << f;
    if (!(atomic_fetch_or_explicit(&reported, bit, memory_order_relaxed) & bit))
        dispatch_source_merge_data(faultSource, bit);
}

static void submit(Entry entry) {
    os_unfair_lock_lock(&queueLock);
    unsigned next = (head + 1) % QUEUE_CAP;
    unsigned used = (head + QUEUE_CAP - tail) % QUEUE_CAP;
    // Preserve room for control transitions even if the log writer is slow.
    if (next == tail || (used > QUEUE_CAP - 16 && entry.kind == Summary)) {
        os_unfair_lock_unlock(&queueLock);
        AQReportFault(AQOverflow);
        return;
    }
    entries[head] = entry;
    head = next;
    os_unfair_lock_unlock(&queueLock);
    dispatch_source_merge_data(drainSource, 1);
}

void AQReportPlan(const AQPlan *p, bool debug) {
    for (unsigned i = 0; i < p->summaries; i++) {
        AQSummary s = p->summary[i];
        if (debug || s.verdict == AQFingerSample || s.verdict == AQWaterSample)
            submit((Entry){.kind=Summary, .flag=debug, .summary=s});
    }
    if (p->finished) submit((Entry){.kind=Done, .label=p->finished});
}

void AQReportStart(AQLabel label, NSString *identifier) {
    Entry entry = { .kind = Start, .label=label };
    [identifier getCString:entry.request maxLength:sizeof entry.request encoding:NSUTF8StringEncoding];
    submit(entry);
}

void AQReportMode(bool enabled) { submit((Entry){.kind=Mode, .flag=enabled}); }

void AQDiagnosticsStart(NSString *report, BOOL ready, BOOL active) {
    worker = dispatch_queue_create(AQ_DOMAIN ".diagnostics", DISPATCH_QUEUE_SERIAL);
    status = [@{@"ready": @(ready), @"active": @(ready && active), @"recording": @0, @"until": @0,
                @"request": @"", @"error": @"", @"selfCheck":report} mutableCopy];
    drainSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, worker);
    dispatch_source_set_event_handler(drainSource, ^{ drain(); });
    dispatch_resume(drainSource);
    faultSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_OR, 0, 0, worker);
    dispatch_source_set_event_handler(faultSource, ^{
        static const char *const messages[AQFaultCount] = {
            "Malformed input. Passing through until the hand lifts.",
            "Transition reserve unavailable. Passing through.",
            "Exception in the filter. Bypassing input processing.",
            "Diagnostic queue saturated. Some summaries were dropped.",
            "Preference changes could not be saved.",
            "Unexpected digitizer source. Passing it through.",
            "Recording request expired or another recording is active.",
            "Invalid HID timestamp. Passing through.",
            "Reserve low. New contact suppressed to preserve existing touch endings."
        };
        unsigned long bits = dispatch_source_get_data(faultSource);
        if (bits & (1ul << AQException)) {
            status[@"ready"] = @NO;
            status[@"active"] = @NO;
            status[@"recording"] = @0;
            status[@"until"] = @0;
            capturing = AQNormal;
        }
        for (unsigned i = 0; i < AQFaultCount; i++) if (bits & (1ul << i)) {
            status[@"error"] = @(messages[i]);
            os_log_error(OS_LOG_DEFAULT, "Aquaman %{public}s", messages[i]);
            logLine(status[@"error"]);
        }
        publish();
    });
    dispatch_resume(faultSource);
    os_log(OS_LOG_DEFAULT, "Aquaman %{public}@", report);
    dispatch_async(worker, ^{ logLine(report); publish(); });
    int token;
    notify_register_dispatch(AQ_PING, &token, worker, ^(int t) { (void)t; AQReportPing(); });
}
