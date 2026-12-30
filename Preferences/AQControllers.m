#import <Preferences/PSListController.h>
#import <Preferences/PSSpecifier.h>
#import "AQStore.h"
#include <math.h>

@interface AQController : PSListController
- (void)refreshRows;
- (void)message:(NSString *)title detail:(NSString *)detail;
- (PSSpecifier *)button:(NSString *)name action:(SEL)action;
- (PSSpecifier *)row:(const AQSetting *)d settings:(AQSettings)settings;
@end

@interface AQThresholdsController : AQController
@end

@interface AQRootListController : AQController
@property(nonatomic, copy) NSString *pending;
@property(nonatomic, strong) NSTimer *countdown;
@property(nonatomic) int statusToken;
@property(nonatomic) int preferenceToken;
@property(nonatomic) BOOL observing;
@property(nonatomic) BOOL acknowledged;
@end

static PSSpecifier *group(NSString *title, NSString *footer) {
    PSSpecifier *s = [PSSpecifier groupSpecifierWithName:title];
    if (footer.length) [s setProperty:footer forKey:@"footerText"];
    return s;
}

static NSString *decimal(double value) {
    return [NSString stringWithFormat:@"%.6g", value];
}

static const AQSetting *item(NSString *key) {
    for (size_t i = 0; i < AQSettingsCount; i++) {
        if ([key isEqualToString:@(AQSettingsTable[i].key)]) return AQSettingsTable + i;
    }
    return NULL;
}

static NSArray<NSString *> *choices(void) {
    return @[@"Disabled", @"Up then Down", @"Down then Up"];
}

@implementation AQController

- (void)refreshRows {
    _specifiers = nil;
    [self reloadSpecifiers];
}

- (void)message:(NSString *)title detail:(NSString *)detail {
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:title message:detail
                                                            preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (PSSpecifier *)button:(NSString *)name action:(SEL)action {
    PSSpecifier *s = [PSSpecifier preferenceSpecifierNamed:name target:self set:NULL get:NULL
                                                   detail:Nil cell:PSButtonCell edit:Nil];
    s.buttonAction = action;
    return s;
}

- (PSSpecifier *)row:(const AQSetting *)d settings:(AQSettings)settings {
    PSSpecifier *s;
    double v = AQGet(&settings, d);
    if (d->control == AQToggle) {
        s = [PSSpecifier preferenceSpecifierNamed:@(d->label) target:self
            set:@selector(setValue:forSetting:) get:@selector(valueForSetting:) detail:Nil cell:PSSwitchCell edit:Nil];
    } else {
        NSString *value = d->control == AQChoice ? choices()[(NSUInteger)v] : decimal(v);
        s = [self button:[NSString stringWithFormat:@"%@   %@",@(d->label),value] action:@selector(edit:)];
    }
    [s setProperty:@(d->key) forKey:@"key"];
    [s setProperty:@YES forKey:@"adjustFontSizeToFitWidth"];
    return s;
}

- (id)valueForSetting:(PSSpecifier *)s {
    const AQSetting *d = item([s propertyForKey:@"key"]);
    AQSettings current = AQReadSettings();
    return d ? @(AQGet(&current,d)) : @0;
}

- (void)setValue:(NSNumber *)number forSetting:(PSSpecifier *)specifier {
    const AQSetting *d = item([specifier propertyForKey:@"key"]);
    if (!d) return;
    AQSettings value = AQReadSettings();
    if (!AQSet(&value, d, number.doubleValue) || !AQValid(&value)) {
        [self message:@"Check the value" detail:@"Keep each minimum below its maximum. The shortest tap must fit within the hold and still times. Counts must be whole numbers."];
    } else if (!AQSaveSettings(value)) {
        [self message:@"Couldn’t save" detail:@"Check preference access and try again."];
    }
    [self refreshRows];
}

- (void)edit:(PSSpecifier *)s {
    const AQSetting *d = item([s propertyForKey:@"key"]);
    if (!d) return;
    NSString *hint = [NSString stringWithFormat:@"%@\n\nRange %@ to %@\nDefault %@",
                      @(d->detail), decimal(d->low), decimal(d->high), decimal(d->initial)];
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@(d->label)
        message:d->control == AQChoice ? @"The volume buttons keep their normal behavior." : hint
        preferredStyle:UIAlertControllerStyleAlert];
    if (d->control == AQChoice) {
        [choices() enumerateObjectsUsingBlock:^(NSString *name, NSUInteger index, BOOL *stop) {
            (void)stop;
            [alert addAction:[UIAlertAction actionWithTitle:name style:UIAlertActionStyleDefault
                handler:^(__unused UIAlertAction *action) { [self setValue:@(index) forSetting:s]; }]];
        }];
    } else {
        AQSettings current = AQReadSettings();
        [alert addTextFieldWithConfigurationHandler:^(UITextField *field) {
            field.text = decimal(AQGet(&current,d));
            field.keyboardType = d->low < 0 ? UIKeyboardTypeNumbersAndPunctuation : UIKeyboardTypeDecimalPad;
            field.clearButtonMode = UITextFieldViewModeAlways;
        }];
        __weak UIAlertController *weakAlert = alert;
        [alert addAction:[UIAlertAction actionWithTitle:@"Save" style:UIAlertActionStyleDefault
            handler:^(__unused UIAlertAction *action) {
                NSString *text = [weakAlert.textFields.firstObject.text stringByReplacingOccurrencesOfString:@"," withString:@"."];
                NSScanner *scanner = [NSScanner scannerWithString:text ?: @""];
                double v;
                if (![scanner scanDouble:&v] || !scanner.isAtEnd || !isfinite(v)) {
                    [self message:@"Enter a number" detail:hint];
                    return;
                }
                [self setValue:@(v) forSetting:s];
            }]];
        [alert addAction:[UIAlertAction actionWithTitle:@"Use default" style:UIAlertActionStyleDefault
            handler:^(__unused UIAlertAction *action) { [self setValue:@(d->initial) forSetting:s]; }]];
    }
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}
@end

@implementation AQThresholdsController
- (NSArray *)specifiers {
    if (_specifiers) return _specifiers;
    self.title = @"Touch thresholds";
    AQSettings settings = AQReadSettings();
    NSMutableArray *rows = [NSMutableArray array];
    NSString *previous = nil;
    for (size_t i = 0; i < AQSettingsCount; ++i) {
        const AQSetting *d = &AQSettingsTable[i];
        if (d->control != AQNumber || d->offset == offsetof(AQSettings, shortcutMs)) continue;
        NSString *section = @(d->group);
        if (![previous isEqualToString:section]) {
            [rows addObject:group(section, previous ? nil : @"Tap a row to view its meaning, limits and default.")];
            previous = section;
        }
        [rows addObject:[self row:d settings:settings]];
    }
    [rows addObject:group(nil,nil)];
    [rows addObject:[self button:@"Reset touch thresholds" action:@selector(resetThresholds)]];
    _specifiers = rows;
    return rows;
}

- (void)resetThresholds {
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"Reset touch thresholds?"
        message:@"Your shortcut, calibration recordings and mode switches stay as they are."
        preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"Reset" style:UIAlertActionStyleDestructive
        handler:^(__unused UIAlertAction *action) {
            AQSettings current = AQReadSettings();
            for (size_t i = 0; i < AQSettingsCount; i++) {
                const AQSetting *d = &AQSettingsTable[i];
                if (d->control == AQNumber && d->offset != offsetof(AQSettings, shortcutMs))
                    AQSet(&current,d,d->initial);
            }
            if (!AQSaveSettings(current)) [self message:@"Couldn’t save" detail:@"Check preference access."];
            [self refreshRows];
        }]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}
@end

static NSString *suggestions(AQSettings *next, unsigned *changed) {
    NSDictionary *profiles = AQRead(AQCalibrationDomain);
    AQProfile water = AQDecodeProfile(profiles[@"water"],AQWater);
    AQProfile finger = AQDecodeProfile(profiles[@"finger"],AQFinger);
    AQSettings current = AQReadSettings();
    *changed = AQSuggest(&current,&water,&finger,next);
    NSMutableString *s = [NSMutableString stringWithFormat:@"Water %u  ·  Wet finger %u",
                          water.count, finger.count];
    if (water.total > water.count || finger.total > finger.count)
        [s appendFormat:@"\nAt most %u samples per label are used.",AQ_SAMPLE_CAP];
    if (water.count < AQ_MIN_SAMPLES || finger.count < AQ_MIN_SAMPLES)
        [s appendString:@"\nRecord at least three contacts of each kind. One-sided suggestions are provisional."];
    if (*changed) {
        [s appendString:@"\n\nSuggested changes"];
        for (size_t i = 0; i < AQSettingsCount; ++i) {
            const AQSetting *d = AQSettingsTable + i;
            double old = AQGet(&current,d), proposed = AQGet(next,d);
            if (old != proposed) [s appendFormat:@"\n%@   %@ → %@", @(d->label),decimal(old),decimal(proposed)];
        }
    } else if (water.count && finger.count) [s appendString:@"\nNo supported changes from these samples."];
    return s;
}

@implementation AQRootListController

- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];
    if (self.observing) return;
    self.observing = YES;
    self.acknowledged = NO;
    __weak AQRootListController *weakSelf = self;
    int status = -1, preferences = -1;
    notify_register_dispatch(AQ_STATUS, &status, dispatch_get_main_queue(), ^(int token) {
        (void)token;
        [weakSelf updateStatus];
    });
    notify_register_dispatch(AQ_CHANGED, &preferences, dispatch_get_main_queue(), ^(int token) {
        (void)token;
        [weakSelf refreshRows];
    });
    self.statusToken = status;
    self.preferenceToken = preferences;
    [self refreshRows];
    notify_post(AQ_PING);
}

- (void)viewDidDisappear:(BOOL)animated {
    [super viewDidDisappear:animated];
    if (self.observing) {
        if (self.statusToken >= 0) notify_cancel(self.statusToken);
        if (self.preferenceToken >= 0) notify_cancel(self.preferenceToken);
        self.observing = NO;
    }
    [self.countdown invalidate];
    self.countdown = nil;
    self.navigationItem.prompt = nil;
}

- (void)updateStatus {
    NSDictionary *state = AQRead(AQRuntimeDomain);
    NSTimeInterval now = NSDate.date.timeIntervalSince1970;
    self.acknowledged = fabs([state[@"updated"] doubleValue] - now) < 4;
    if (self.pending && [state[@"request"] isEqual:self.pending]) self.pending = nil;
    [self.countdown invalidate];
    self.countdown = nil;
    self.navigationItem.prompt = nil;
    double end = [state[@"until"] doubleValue];
    if (self.acknowledged && [state[@"recording"] integerValue] && end > now) {
        NSString *kind = [state[@"recording"] integerValue] == AQWater ? @"water" : @"wet finger";
        __weak AQRootListController *weakSelf = self;
        self.countdown = [NSTimer scheduledTimerWithTimeInterval:.25 repeats:YES block:^(NSTimer *t) {
            NSInteger left = (NSInteger)ceil(end - NSDate.date.timeIntervalSince1970);
            if (left <= 0 || !weakSelf) {
                [t invalidate];
                weakSelf.navigationItem.prompt = nil;
                notify_post(AQ_PING);
                return;
            }
            weakSelf.navigationItem.prompt = [NSString stringWithFormat:@"Recording %@ · %ld s",kind,(long)left];
        }];
        [self.countdown fire];
    }
    [self refreshRows];
}

- (NSArray *)specifiers {
    if (_specifiers) return _specifiers;
    self.title = @"Aquaman";
    AQSettings cfg = AQReadSettings();
    NSDictionary *state = AQRead(AQRuntimeDomain);
    BOOL ready = self.acknowledged && [state[@"ready"] boolValue];
    BOOL recording = ready && [state[@"recording"] integerValue] != AQNormal;
    NSString *status = !self.acknowledged ? @"Waiting for backboardd. If this persists, check injection and restart userspace." :
        !ready ? @"Filtering unavailable. Input is passing through. Open Startup check below." :
        [state[@"active"] boolValue] ? @"Shower Mode is on. Deliberate touches may start slightly later." :
                                      @"Shower Mode is off. New touches pass through normally.";
    if ([state[@"error"] length]) status = [status stringByAppendingFormat:@"\n%@",state[@"error"]];
    NSMutableArray *rows = [NSMutableArray array];
    [rows addObject:group(@"System input",status)];
    [rows addObject:[self row:item(@"enabled") settings:cfg]];
    [rows addObject:[self row:item(@"single") settings:cfg]];
    [rows addObject:group(@"Hardware shortcut",@"Both presses also adjust volume. During calibration the shortcut stops recording and turns Shower Mode off.")];
    [rows addObject:[self row:item(@"shortcut") settings:cfg]];
    [rows addObject:[self row:item(@"shortcutMs") settings:cfg]];

    [rows addObject:group(@"Calibration", @"Each recording blocks screen touches for 15 seconds. Start with water alone. Then dry the screen and tap or swipe with one wet finger. The timer in backboardd restores input automatically.")];
    for (NSString *title in @[@"Record water", @"Record wet finger"]) {
        PSSpecifier *s = [self button:title action:@selector(record:)];
        [s setProperty:[title isEqualToString:@"Record water"] ? @(AQWater) : @(AQFinger) forKey:@"sample"];
        [s setProperty:@(ready && !recording && !self.pending) forKey:@"enabled"];
        [rows addObject:s];
    }
    AQSettings proposed;
    unsigned changes;
    NSString *preview = suggestions(&proposed,&changes);
    [rows addObject:group(@"Results", preview)];
    PSSpecifier *apply = [self button:@"Apply suggested thresholds" action:@selector(apply)];
    [apply setProperty:@(changes && !recording && !self.pending) forKey:@"enabled"];
    [rows addObject:apply];
    [rows addObject:group(@"Tuning",nil)];
    [rows addObject:[PSSpecifier preferenceSpecifierNamed:@"Touch thresholds" target:self set:NULL get:NULL
        detail:AQThresholdsController.class cell:PSLinkCell edit:Nil]];
    [rows addObject:group(@"Diagnostics",@"Open " AQ_LOG_PATH " in Filza. Logging is capped at 512 KiB. Contact summaries omit raw coordinates.\n\nIn Shower Mode, green means accepted and red means rejected. The overlay pauses during calibration. Turn it off before entering sensitive information.")];
    [rows addObject:[self row:item(@"debug") settings:cfg]];
    [rows addObject:[self row:item(@"overlay") settings:cfg]];
    [rows addObject:[self button:@"Startup check" action:@selector(check)]];
    [rows addObject:[self button:@"Copy calibration and settings" action:@selector(copyResults)]];
    _specifiers = rows;
    return rows;
}

- (void)record:(PSSpecifier *)s {
    AQLabel label = (AQLabel)[[s propertyForKey:@"sample"] integerValue];
    if (!self.acknowledged || self.pending || self.countdown.valid) return;
    self.pending = AQStartRequest(label);
    if (!self.pending) {
        [self message:@"Recording didn’t start" detail:@"The request could not be saved."];
        return;
    }
    [self refreshRows];
    NSString *expected = self.pending;
    __weak AQRootListController *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_SEC),dispatch_get_main_queue(), ^{
        if (![weakSelf.pending isEqual:expected]) return;
        weakSelf.pending = nil;
        [weakSelf refreshRows];
        [weakSelf message:@"Recording unconfirmed" detail:@"backboardd did not acknowledge this recording. Check Startup check before retrying."];
    });
}

- (void)apply {
    unsigned changes;
    AQSettings proposed;
    suggestions(&proposed,&changes);
    if (changes && AQSaveSettings(proposed)) [self message:@"Thresholds applied" detail:@"The filter has been notified. No respring is needed."];
    else [self message:@"No changes applied" detail:@"Review your samples and try again."];
    [self refreshRows];
}

- (void)check {
    notify_post(AQ_PING);
    __weak AQRootListController *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC),dispatch_get_main_queue(), ^{
        NSDictionary *state = AQRead(AQRuntimeDomain);
        NSString *text = state[@"selfCheck"];
        NSString *detail = @"No check received. Verify that your jailbreak injects tweaks into backboardd.";
        if ([text isKindOfClass:NSString.class] && text.length) {
            unsigned long long n = [state[@"screenReports"] unsignedLongLongValue];
            detail = [NSString stringWithFormat:@"Screen reports since startup  %llu\n\n%@", n, text];
            if (!n && [state[@"ready"] boolValue])
                detail = [detail stringByAppendingString:@"\n\nNo built-in screen events yet. Touch the screen and check again before recording."];
        }
        BOOL live = weakSelf.acknowledged && fabs([state[@"updated"] doubleValue] - NSDate.date.timeIntervalSince1970) < 4;
        [weakSelf message:live ? @"Startup check" : @"Last saved startup check" detail:detail];
    });
}

- (void)copyResults {
    NSDictionary *output = @{@"settings":AQRead(AQPreferencesDomain),
        @"profiles":AQRead(AQCalibrationDomain), @"runtime":AQRead(AQRuntimeDomain)};
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:output
        format:NSPropertyListXMLFormat_v1_0 options:0 error:nil];
    if (!data) { [self message:@"Couldn’t copy" detail:@"The results were unavailable."]; return; }
    UIPasteboard.generalPasteboard.string = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    [self message:@"Results copied" detail:@"The clipboard contains settings, calibration percentiles and the startup check. The debug log is separate."];
}
@end
