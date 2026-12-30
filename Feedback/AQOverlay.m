#import "AQOverlay.h"
#import "AQStore.h"
#import "AQChannel.h"
#import <objc/runtime.h>
#import <os/log.h>
#include <string.h>
#include <time.h>

@protocol AQLockStatus <NSObject>
+ (id<AQLockStatus>)sharedInstanceIfExists;
- (BOOL)isUILocked;
@end

@interface AQMarkerView : UIView {
    AQDisplay _display;
}
- (void)show:(AQDisplay)display;
@end

@implementation AQMarkerView
- (void)show:(AQDisplay)display {
    _display = display;
    [self setNeedsDisplay];
}

- (void)drawRect:(CGRect)dirty {
    (void)dirty;
    CGContextRef c = UIGraphicsGetCurrentContext();
    if (!c) return;
    id<UICoordinateSpace> space = UIScreen.mainScreen.fixedCoordinateSpace;
    CGRect bounds = space.bounds;
    CGContextSetLineCap(c,kCGLineCapRound);
    for (unsigned i = 0; i < AQ_PATHS; i++) {
        AQDot dot = _display.dots[i];
        if (dot.color == AQNoDot) continue;
        CGPoint p = CGPointMake(CGRectGetMinX(bounds) + dot.x * CGRectGetWidth(bounds),
                                CGRectGetMinY(bounds) + dot.y * CGRectGetHeight(bounds));
        p = [self convertPoint:p fromCoordinateSpace:space];
        CGRect ring = CGRectMake(p.x-12,p.y-12,24,24);
        BOOL green = dot.color == AQGreen;
        CGFloat r = green ? .16 : 1, g = green ? .91 : .21, b = green ? .40 : .22;
        CGContextSetRGBFillColor(c,r,g,b,.25);
        CGContextFillEllipseInRect(c,ring);
        CGContextSetRGBStrokeColor(c,0,0,0,.52);
        CGContextSetLineWidth(c,4);
        CGContextStrokeEllipseInRect(c,ring);
        CGContextSetRGBStrokeColor(c,r,g,b,1);
        CGContextSetLineWidth(c,2.5);
        CGContextStrokeEllipseInRect(c,ring);
        if (green) {
            CGContextSetRGBFillColor(c,r,g,b,1);
            CGContextFillEllipseInRect(c,CGRectMake(p.x-3,p.y-3,6,6));
        } else {
            CGContextMoveToPoint(c,p.x-4,p.y-4);
            CGContextAddLineToPoint(c,p.x+4,p.y+4);
            CGContextMoveToPoint(c,p.x-4,p.y+4);
            CGContextAddLineToPoint(c,p.x+4,p.y-4);
            CGContextStrokePath(c);
        }
    }
}
@end

// Main run loop only. A separate window prevents a feedback banner's fade-out
// from removing a live marker. Neither window can become the key window here.
static NSTimer *timer;
static UIWindow *window;
static AQMarkerView *markers;
static AQChannel channel;
static int requestToken = -1;
static uint64_t started, lastResponse, retryAfter;

static BOOL safeToShow(void) {
    if (UIScreen.mainScreen.isCaptured) return NO;
    static Class<AQLockStatus> cls;
    static dispatch_once_t checked;
    dispatch_once(&checked, ^{
        Class candidate = objc_lookUpClass("SBLockScreenManager");
        Method manager = candidate ? class_getClassMethod(candidate,@selector(sharedInstanceIfExists)) : NULL;
        Method status = candidate ? class_getInstanceMethod(candidate,@selector(isUILocked)) : NULL;
        const char *get = manager ? method_getTypeEncoding(manager) : NULL;
        const char *read = status ? method_getTypeEncoding(status) : NULL;
        if (get && read && !strcmp(get,"@16@0:8") && !strcmp(read,"B16@0:8")) cls = candidate;
        else os_log_error(OS_LOG_DEFAULT,"Aquaman overlay disabled because lock state is unavailable");
    });
    if (!cls) return NO;
    id<AQLockStatus> lock = [cls sharedInstanceIfExists];
    return [lock respondsToSelector:@selector(isUILocked)] && ![lock isUILocked];
}

static void disconnect(void) {
    window.hidden = YES;
    window = nil;
    markers = nil;
    if (requestToken < 0) return;
    notify_set_state(requestToken,0);
    notify_cancel(requestToken);
    requestToken = -1;
    AQChannelClose(&channel);
    AQWrite(@AQ_VIEWER_DOMAIN,@{@"session":@""});
    notify_post(AQ_VIEWER_CHANGED);
}

static BOOL connectViewer(uint64_t now) {
    NSString *session = NSUUID.UUID.UUIDString;
    if (!AQChannelOpen(&channel,session.UTF8String)) return NO;
    int token;
    if (notify_register_check(channel.request,&token) != NOTIFY_STATUS_OK) {
        AQChannelClose(&channel);
        return NO;
    }
    requestToken = token;
    if (!AQWrite(@AQ_VIEWER_DOMAIN,@{@"session":session})) {
        disconnect();
        return NO;
    }
    started = lastResponse = now;
    notify_post(AQ_VIEWER_CHANGED);
    return YES;
}

static void render(AQDisplay display) {
    BOOL any = NO;
    for (unsigned i = 0; i < AQ_PATHS; ++i) any |= display.dots[i].color != AQNoDot;
    if (!any) {
        if (!window || window.hidden) return;
        window.hidden = YES;
        [markers show:(AQDisplay){0}];
        return;
    }
    if (!window) {
        window = AQFeedbackWindow();
        UIView *root = window.rootViewController.view;
        markers = [[AQMarkerView alloc] initWithFrame:root.bounds];
        markers.backgroundColor = UIColor.clearColor;
        markers.opaque = NO;
        markers.userInteractionEnabled = NO;
        markers.contentMode = UIViewContentModeRedraw;
        markers.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [root addSubview:markers];
    }
    [markers show:display];
    window.hidden = NO;
}

static void updateFrame(void) {
    if (!safeToShow()) {
        disconnect();
        timer.fireDate = [NSDate dateWithTimeIntervalSinceNow:.35];
        return;
    }
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / NSEC_PER_MSEC;
    if (requestToken < 0) {
        if (now < retryAfter) return;
        if (!connectViewer(now)) {
            retryAfter = now + 3000;
            return;
        }
    }
    AQDisplay display;
    if (AQChannelRead(&channel,started,now,&display)) lastResponse = now;
    else if (now - lastResponse > 1500) {
        // A daemon restart or a lost initial wakeup can lose our subscription.
        lastResponse = now;
        notify_post(AQ_VIEWER_CHANGED);
    }
    render(display);
    if (notify_set_state(requestToken,now) == NOTIFY_STATUS_OK) notify_post(channel.request);
}

void AQUpdateOverlay(BOOL enabled) {
    if (!enabled) {
        [timer invalidate];
        timer = nil;
        disconnect();
        return;
    }
    if (timer) return;
    retryAfter = 0;
    timer = [NSTimer timerWithTimeInterval:1.0/30 repeats:YES block:^(NSTimer *t) {
        (void)t;
        @try { updateFrame(); }
        @catch (NSException *exception) {
            (void)exception;
            AQUpdateOverlay(NO);
            os_log_error(OS_LOG_DEFAULT,"Aquaman disabled the live display after a UI error");
        }
    }];
    timer.tolerance = .003;
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
}
