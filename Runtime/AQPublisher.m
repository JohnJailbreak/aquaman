#import "AQPublisher.h"
#import "AQStore.h"
#import "AQChannel.h"
#import <os/log.h>
#include <time.h>

// All of this state belongs to the display queue. It is independent of the HID
// scheduler, the calibration clock, and the diagnostic writer.
static dispatch_queue_t displayQueue;
static dispatch_source_t expiry;
static AQChannel channel;
static NSString *session;
static int pullToken = -1;
static uint64_t connected, lastPull;

static uint64_t uptimeMS(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / NSEC_PER_MSEC;
}

static void disconnect(void) {
    if (pullToken >= 0) {
        notify_cancel(pullToken);
        pullToken = -1;
    }
    if (expiry) {
        dispatch_source_cancel(expiry);
        expiry = nil;
    }
    AQChannelClose(&channel);
    connected = lastPull = 0;
    session = nil;
}

static void expireIfIdle(void) {
    if (!channel.written || !expiry) return;
    uint64_t age = uptimeMS() - lastPull;
    if (age >= AQDisplayFreshMS) AQChannelClear(&channel);
    else dispatch_source_set_timer(expiry, dispatch_time(DISPATCH_TIME_NOW,
        (int64_t)(AQDisplayFreshMS - age) * NSEC_PER_MSEC), DISPATCH_TIME_FOREVER, NSEC_PER_MSEC);
}

static void respond(int token) {
    uint64_t stamp = 0, now = uptimeMS();
    if (token != pullToken || notify_get_state(token,&stamp) != NOTIFY_STATUS_OK ||
        stamp < connected || stamp <= lastPull || stamp > now || now - stamp > AQDisplayFreshMS) return;
    lastPull = stamp;
    AQDisplay snapshot;
    if (!AQCopyDisplay((double)connected, &snapshot)) return;
    AQDisplayFrame frame = AQPackDisplay(&snapshot,stamp);
    bool idle = !channel.written;
    if (!AQChannelPublish(&channel,&frame)) return;
    if (idle && channel.written) expireIfIdle();
}

static void refreshViewer(void) {
    @autoreleasepool {
        @try {
            AQSettings settings = AQReadSettings();
            NSString *name = nil;
            if (settings.enabled != 0 && settings.overlay != 0) name = AQRead(@AQ_VIEWER_DOMAIN)[@"session"];
            if (![name isKindOfClass:NSString.class] || name.length != 36) {
                disconnect();
                return;
            }
            if ([name isEqualToString:session]) return;
            disconnect();
            if (!AQChannelOpen(&channel,name.UTF8String)) return;
            expiry = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,displayQueue);
            if (!expiry) { disconnect(); return; }
            dispatch_source_set_timer(expiry,DISPATCH_TIME_FOREVER,DISPATCH_TIME_FOREVER,0);
            dispatch_source_set_event_handler(expiry, ^{ expireIfIdle(); });
            dispatch_resume(expiry);
            connected = uptimeMS();
            int token;
            if (notify_register_dispatch(channel.request,&token,displayQueue,^(int t) {
                if (session == name) respond(t);
            }) != NOTIFY_STATUS_OK) {
                disconnect();
                return;
            }
            pullToken = token;
            session = name;
        } @catch (NSException *exception) {
            (void)exception;
            disconnect();
            os_log_error(OS_LOG_DEFAULT,"Aquaman display channel unavailable");
        }
    }
}

void AQStartPublisher(bool enabled) {
    displayQueue = dispatch_queue_create(AQ_DOMAIN ".display",DISPATCH_QUEUE_SERIAL);
    int token;
    notify_handler_t refresh = ^(int t) { (void)t; refreshViewer(); };
    notify_register_dispatch(AQ_VIEWER_CHANGED,&token,displayQueue,refresh);
    notify_register_dispatch(AQ_CHANGED,&token,displayQueue,refresh);
    if (enabled) dispatch_async(displayQueue, ^{ refreshViewer(); });
}
