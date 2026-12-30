#import <UIKit/UIKit.h>
#import <CoreMotion/CoreMotion.h>
#import <os/log.h>
#import "AQStore.h"
#import "AQOverlay.h"

static UIWindow *banner;
static CMMotionManager *motion;
static NSTimer *gravityTimer;
static int gravityToken = -1;
static double gravityX, gravityY, sampleTime;
static BOOL tracking;

@interface AQPassiveWindow : UIWindow
@end

@implementation AQPassiveWindow
- (BOOL)canBecomeKeyWindow { return NO; }
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    (void)point;
    (void)event;
    return nil;
}
@end

UIWindow *AQFeedbackWindow(void) {
    UIWindowScene *scene = nil;
    for (UIScene *candidate in UIApplication.sharedApplication.connectedScenes) {
        if (![candidate isKindOfClass:UIWindowScene.class]) continue;
        UIWindowScene *windowScene = (UIWindowScene *)candidate;
        if (windowScene.screen != UIScreen.mainScreen) continue;
        if (!scene || candidate.activationState == UISceneActivationStateForegroundActive) scene = windowScene;
    }
    UIWindow *w = scene ? [[AQPassiveWindow alloc] initWithWindowScene:scene] :
                          [[AQPassiveWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    w.backgroundColor = UIColor.clearColor;
    w.windowLevel = UIWindowLevelAlert + 2;
    w.userInteractionEnabled = NO;
    w.accessibilityElementsHidden = YES;
    w.rootViewController = [UIViewController new];
    w.rootViewController.view.backgroundColor = UIColor.clearColor;
    return w;
}

static void feedback(BOOL enabled) {
    UIImpactFeedbackGenerator *impact = [[UIImpactFeedbackGenerator alloc]
        initWithStyle:enabled ? UIImpactFeedbackStyleMedium : UIImpactFeedbackStyleLight];
    [impact impactOccurred];
    banner.hidden = YES;
    UIWindow *w = AQFeedbackWindow();
    banner = w;
    UIView *root = w.rootViewController.view;
    UIBlurEffect *blur = [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThickMaterialDark];
    UIVisualEffectView *pill = [[UIVisualEffectView alloc] initWithEffect:blur];
    pill.layer.cornerRadius = 23;
    pill.clipsToBounds = YES;
    pill.translatesAutoresizingMaskIntoConstraints = NO;
    UIImageView *icon = [[UIImageView alloc] initWithImage:[UIImage systemImageNamed:enabled ? @"drop.fill" : @"drop"]];
    icon.tintColor = enabled ? UIColor.systemCyanColor : UIColor.lightGrayColor;
    icon.contentMode = UIViewContentModeScaleAspectFit;
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    UILabel *label = [UILabel new];
    label.text = enabled ? @"Shower Mode on" : @"Shower Mode off";
    label.font = [UIFont systemFontOfSize:16 weight:UIFontWeightSemibold];
    label.textColor = UIColor.whiteColor;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    [root addSubview:pill];
    [pill.contentView addSubview:icon];
    [pill.contentView addSubview:label];
    [NSLayoutConstraint activateConstraints:@[
        [pill.centerXAnchor constraintEqualToAnchor:root.centerXAnchor],
        [pill.topAnchor constraintEqualToAnchor:root.safeAreaLayoutGuide.topAnchor constant:12],
        [pill.heightAnchor constraintEqualToConstant:46],
        [icon.leadingAnchor constraintEqualToAnchor:pill.contentView.leadingAnchor constant:17],
        [icon.centerYAnchor constraintEqualToAnchor:pill.contentView.centerYAnchor],
        [icon.widthAnchor constraintEqualToConstant:19],
        [icon.heightAnchor constraintEqualToConstant:22],
        [label.centerYAnchor constraintEqualToAnchor:pill.contentView.centerYAnchor],
        [label.leadingAnchor constraintEqualToAnchor:icon.trailingAnchor constant:8],
        [label.trailingAnchor constraintEqualToAnchor:pill.contentView.trailingAnchor constant:-19]
    ]];
    w.hidden = NO; // Never make this window key.
    pill.transform = CGAffineTransformMakeTranslation(0, -12);
    pill.alpha = 0;
    [UIView animateWithDuration:.16 animations:^{
        pill.alpha = 1;
        pill.transform = CGAffineTransformIdentity;
    } completion:^(BOOL finished) {
        (void)finished;
        [UIView animateWithDuration:.18 delay:1.05 options:UIViewAnimationOptionCurveEaseIn
            animations:^{ pill.alpha = 0; } completion:^(BOOL complete) {
                (void)complete;
                w.hidden = YES;
                if (banner == w) banner = nil;
            }];
    }];
}

static void publishGravity(void) {
    if (gravityToken < 0) return;
    double x = gravityX, y = gravityY;
    if (!tracking) x = y = 0;
    else if (!sampleTime || NSProcessInfo.processInfo.systemUptime - sampleTime > 1) {
        switch (UIDevice.currentDevice.orientation) {
            case UIDeviceOrientationPortrait: x = 0; y = 1; break;
            case UIDeviceOrientationPortraitUpsideDown: x = 0; y = -1; break;
            case UIDeviceOrientationLandscapeLeft: x = -1; y = 0; break;
            case UIDeviceOrientationLandscapeRight: x = 1; y = 0; break;
            default: x = y = 0; break;
        }
    }
    CGSize size = UIScreen.mainScreen.nativeBounds.size;
    double ratio = MAX(size.width,size.height) / MAX(1, MIN(size.width,size.height));
    if (notify_set_state(gravityToken, AQGravityWord(x,y,ratio)) == NOTIFY_STATUS_OK)
        notify_post(AQ_GRAVITY);
}

static void trackGravity(BOOL active) {
    if (tracking == active) return;
    tracking = active;
    [gravityTimer invalidate];
    gravityTimer = nil;
    sampleTime = gravityX = gravityY = 0;
    if (!active) {
        [motion stopAccelerometerUpdates];
        [UIDevice.currentDevice endGeneratingDeviceOrientationNotifications];
        publishGravity();
        return;
    }
    [UIDevice.currentDevice beginGeneratingDeviceOrientationNotifications];
    // Physical orientation is available without requesting motion authorization.
    // A host with an existing motion purpose can also supply continuous tilt.
    if ([NSBundle.mainBundle objectForInfoDictionaryKey:@"NSMotionUsageDescription"]) {
        if (!motion) motion = [CMMotionManager new];
        if (motion.isAccelerometerAvailable) {
            motion.accelerometerUpdateInterval = .1;
            [motion startAccelerometerUpdatesToQueue:NSOperationQueue.mainQueue
                withHandler:^(CMAccelerometerData *data, NSError *error) {
                    if (!tracking || !data || error) return;
                    double mix = sampleTime ? .25 : 1;
                    gravityX += mix * (data.acceleration.x - gravityX);
                    gravityY += mix * (-data.acceleration.y - gravityY);
                    sampleTime = NSProcessInfo.processInfo.systemUptime;
                }];
        }
    }
    gravityTimer = [NSTimer scheduledTimerWithTimeInterval:.25 repeats:YES block:^(NSTimer *t) {
        (void)t; publishGravity();
    }];
    publishGravity();
}

static void refresh(void) {
    NSDictionary *state = AQRead(AQRuntimeDomain);
    BOOL ready = [state[@"ready"] boolValue], active = [state[@"active"] boolValue];
    BOOL recording = [state[@"recording"] integerValue] != AQNormal;
    trackGravity(ready && (active || recording));
    AQSettings settings = AQReadSettings();
    AQUpdateOverlay(ready && active && !recording && settings.enabled != 0 && settings.overlay != 0);
}

static void relayLog(void) {
    static uint64_t last;
    NSArray *pending = AQRead(@AQ_DOMAIN ".relay")[@"lines"];
    if (![pending isKindOfClass:NSArray.class] || pending.count > 32) return;
    if (!last) last = [AQRead(@AQ_DOMAIN ".writer")[@"last"] unsignedLongLongValue];
    uint64_t previous = last;
    for (NSDictionary *entry in pending) {
        if (![entry isKindOfClass:NSDictionary.class]) continue;
        NSNumber *number = entry[@"seq"];
        NSString *text = entry[@"text"];
        if (![number isKindOfClass:NSNumber.class] || ![text isKindOfClass:NSString.class] ||
            text.length > 4096 || number.unsignedLongLongValue <= last) continue;
        if (!AQAppendLog(text)) {
            os_log_error(OS_LOG_DEFAULT, "Aquaman could not write the contact log from SpringBoard");
            break;
        }
        last = number.unsignedLongLongValue;
    }
    if (last != previous) AQWrite(@AQ_DOMAIN ".writer", @{@"last":@(last)});
}

__attribute__((constructor)) static void installFeedback(void) {
    @autoreleasepool {
        dispatch_queue_t main = dispatch_get_main_queue();
        dispatch_queue_t writer = dispatch_queue_create(AQ_DOMAIN ".log-writer", DISPATCH_QUEUE_SERIAL);
        int token;
        notify_register_check(AQ_GRAVITY, &gravityToken);
        notify_register_dispatch(AQ_STATUS, &token, main, ^(int t) { (void)t; refresh(); });
        notify_register_dispatch(AQ_CHANGED, &token, main, ^(int t) { (void)t; refresh(); });
        notify_register_dispatch(AQ_FEEDBACK, &token, main, ^(int t) {
            (void)t;
            feedback([AQRead(AQRuntimeDomain)[@"active"] boolValue]);
        });
        notify_register_dispatch(AQ_LOG_READY, &token, writer, ^(int t) { (void)t; relayLog(); });
        dispatch_async(writer, ^{ relayLog(); });
        dispatch_async(main, ^{ refresh(); notify_post(AQ_PING); });
    }
}
