#import <ControlCenterUIKit/CCUIToggleModule.h>
#import <objc/runtime.h>
#import "AQStore.h"
#include <math.h>

// This class only lives in the optional bundle in CCSupport's module directory.
@interface AQShowerModule : CCUIToggleModule {
    int _statusToken;
    BOOL _ready, _active, _recording;
}
@end

@implementation AQShowerModule

- (instancetype)init {
    self = [super init];
    if (!self) return nil;
    _statusToken = -1;
    // Provider manager is implemented by CCSupport 1.3+. Stay inert if some
    // other bundle scanner instantiated us without the loader in this process.
    if (!objc_lookUpClass("CCSModuleProviderManager")) return self;
    __weak AQShowerModule *weakSelf = self;
    int token;
    if (notify_register_dispatch(AQ_STATUS, &token, dispatch_get_main_queue(), ^(int t) {
        (void)t;
        [weakSelf updateFromDaemon];
    }) == NOTIFY_STATUS_OK) {
        _statusToken = token;
        notify_post(AQ_PING);
    }
    return self;
}

- (void)dealloc {
    if (_statusToken >= 0) notify_cancel(_statusToken);
}

- (void)updateFromDaemon {
    NSDictionary *status = AQRead(AQRuntimeDomain);
    double age = NSDate.date.timeIntervalSince1970 - [status[@"updated"] doubleValue];
    _ready = fabs(age) < 4 && [status[@"ready"] boolValue];
    _active = _ready && [status[@"active"] boolValue];
    _recording = [status[@"recording"] integerValue] != AQNormal;
    [super refreshState];
}

- (UIImage *)iconGlyph {
    return [UIImage systemImageNamed:@"drop" withConfiguration:
        [UIImageSymbolConfiguration configurationWithPointSize:21 weight:UIImageSymbolWeightSemibold]];
}

- (UIImage *)selectedIconGlyph {
    return [UIImage systemImageNamed:@"drop.fill" withConfiguration:
        [UIImageSymbolConfiguration configurationWithPointSize:21 weight:UIImageSymbolWeightSemibold]];
}

- (UIColor *)selectedColor { return UIColor.systemCyanColor; }
- (NSString *)accessibilityLabel { return @"Shower Mode"; }
- (BOOL)isSelected { return _active; }

- (void)setSelected:(BOOL)selected {
    // Feedback and selection both follow the daemon's acknowledgement. A tap
    // cannot indicate that filtering is enabled if the hook failed preflight.
    if (_statusToken >= 0) {
        if (_ready && !_recording && selected != _active) AQSaveMode(selected);
        notify_post(AQ_PING);
    }
    [super refreshState];
}

@end
