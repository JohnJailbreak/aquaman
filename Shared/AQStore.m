#import "AQStore.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

NSString *const AQPreferencesDomain = @AQ_DOMAIN;
NSString *const AQRuntimeDomain = @AQ_DOMAIN ".runtime";
NSString *const AQCalibrationDomain = @AQ_DOMAIN ".calibration";
NSString *const AQRequestDomain = @AQ_DOMAIN ".request";

static NSString *preferencePath(NSString *domain) {
    return [NSString stringWithFormat:@"/var/mobile/Library/Preferences/%@.plist", domain];
}

NSDictionary *AQRead(NSString *domain) {
    CFStringRef app = (__bridge CFStringRef)domain;
    CFPreferencesSynchronize(app, kCFPreferencesCurrentUser, kCFPreferencesAnyHost);
    NSDictionary *d = CFBridgingRelease(CFPreferencesCopyMultiple(NULL, app, kCFPreferencesCurrentUser,
                                                                 kCFPreferencesAnyHost));
    if (!d.count) {
        NSURL *url = [NSURL fileURLWithPath:preferencePath(domain)];
        d = [NSDictionary dictionaryWithContentsOfURL:url error:nil];
    }
    return [d isKindOfClass:NSDictionary.class] ? d : @{};
}

BOOL AQWrite(NSString *domain, NSDictionary *changes) {
    CFStringRef app = (__bridge CFStringRef)domain;
    CFPreferencesSetMultiple((__bridge CFDictionaryRef)changes, NULL, app, kCFPreferencesCurrentUser,
                             kCFPreferencesAnyHost);
    if (CFPreferencesSynchronize(app, kCFPreferencesCurrentUser, kCFPreferencesAnyHost)) return YES;
    NSMutableDictionary *d = [AQRead(domain) mutableCopy];
    [d addEntriesFromDictionary:changes];
    NSURL *url = [NSURL fileURLWithPath:preferencePath(domain)];
    return [d writeToURL:url error:nil];
}

AQSettings AQReadSettings(void) {
    NSDictionary *d = AQRead(AQPreferencesDomain);
    AQSettings s = AQDefaults();
    for (size_t i = 0; i < AQSettingsCount; ++i) {
        const AQSetting *item = &AQSettingsTable[i];
        id v = d[@(item->key)];
        if (!v) continue;
        if (![v isKindOfClass:NSNumber.class] || !AQSet(&s, item, [v doubleValue])) return AQDefaults();
    }
    return AQValid(&s) ? s : AQDefaults();
}

static BOOL saveChanges(NSDictionary *values) {
    if (!AQWrite(AQPreferencesDomain, values)) return NO;
    notify_post(AQ_CHANGED);
    return YES;
}

// Remote controls must not overwrite a simultaneous edit to another setting.
BOOL AQSaveMode(BOOL enabled) {
    return saveChanges(@{@"enabled": @(enabled)});
}

BOOL AQSaveSettings(AQSettings settings) {
    if (!AQValid(&settings)) return NO;
    NSMutableDictionary *values = [NSMutableDictionary dictionaryWithCapacity:AQSettingsCount];
    for (size_t i = 0; i < AQSettingsCount; i++) {
        const AQSetting *d = &AQSettingsTable[i];
        values[@(d->key)] = @(AQGet(&settings,d));
    }
    return saveChanges(values);
}

NSString *AQStartRequest(AQLabel label) {
    NSString *request = NSUUID.UUID.UUIDString;
    if (!AQWrite(AQRequestDomain, @{@"id": request, @"label": @(label),
                                     @"sent": @(NSDate.date.timeIntervalSince1970)})) return nil;
    notify_post(AQ_RECORD);
    return request;
}

NSDictionary *AQEncodeProfile(AQProfile profile) {
    NSMutableDictionary *result = [@{@"count": @(profile.count), @"total": @(profile.total),
        @"label": @(profile.label), @"date": NSDate.date} mutableCopy];
    for (unsigned i = 0; i < AQMetricCount; ++i) {
        AQPercentiles p = profile.metric[i];
        if (p.n) result[@(AQMetricKeys[i])] = @{@"n":@(p.n), @"p05":@(p.low),
                                                @"median":@(p.median), @"p95":@(p.high)};
    }
    return result;
}

static double number(id object) {
    return [object isKindOfClass:NSNumber.class] ? [object doubleValue] : 0;
}

static unsigned count(id object, unsigned max) {
    return (unsigned)fmax(0, fmin(max, number(object)));
}

AQProfile AQDecodeProfile(NSDictionary *profile, AQLabel label) {
    AQProfile result = {.label=label};
    if (![profile isKindOfClass:NSDictionary.class] || number(profile[@"label"]) != label) return result;
    result.count = count(profile[@"count"], AQ_SAMPLE_CAP);
    result.total = count(profile[@"total"], UINT32_MAX);
    for (unsigned i = 0; i < AQMetricCount; ++i) {
        NSDictionary *p = profile[@(AQMetricKeys[i])];
        if (![p isKindOfClass:NSDictionary.class]) continue;
        result.metric[i] = (AQPercentiles){count(p[@"n"],result.count), number(p[@"p05"]),
                                           number(p[@"median"]), number(p[@"p95"])};
    }
    return result;
}

BOOL AQAppendLog(NSString *text) {
    NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
    if (!data.length || data.length > AQ_LOG_LIMIT) return NO;
    int fd = open(AQ_LOG_PATH, O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0) return NO;
    struct stat info;
    BOOL ok = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_nlink == 1;
    if (ok && info.st_size > AQ_LOG_LIMIT - (off_t)data.length) ok = ftruncate(fd, 0) == 0;
    size_t used = 0;
    while (ok && used < data.length) {
        ssize_t n = write(fd, (const uint8_t *)data.bytes + used, data.length - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ok = NO; break; }
        used += (size_t)n;
    }
    close(fd);
    return ok;
}

uint64_t AQGravityWord(double x, double y, double aspect) {
    uint16_t xx = (uint16_t)(int16_t)lrint(fmin(1, fmax(-1, x)) * 10000);
    uint16_t yy = (uint16_t)(int16_t)lrint(fmin(1, fmax(-1, y)) * 10000);
    uint16_t ratio = (uint16_t)lrint(fmax(1, fmin(4, aspect)) * 10000);
    return (uint64_t)xx | ((uint64_t)yy << 16) | ((uint64_t)ratio << 32);
}

AQGravity AQGravityFromWord(uint64_t word) {
    return (AQGravity){ (int16_t)word / 10000.0, (int16_t)(word >> 16) / 10000.0,
                        (uint16_t)(word >> 32) / 10000.0 };
}
