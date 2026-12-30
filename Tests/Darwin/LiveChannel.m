// macOS integration test. Use the production publisher and a different
// process for the reader. Only the preferences and the HID snapshot are fake.
#import <Foundation/Foundation.h>
#import "AQPublisher.h"
#import "AQChannel.h"
#import "AQStore.h"
#include <errno.h>
#include <math.h>
#include <time.h>
#include <unistd.h>

static NSString *session;

AQSettings AQReadSettings(void) {
    return (AQSettings){.enabled=1,.overlay=1};
}

NSDictionary *AQRead(NSString *domain) {
    return [domain isEqualToString:@AQ_VIEWER_DOMAIN] ? @{@"session":session} : @{};
}

bool AQCopyDisplay(double since, AQDisplay *result) {
    if (since == 0) return false;
    for (unsigned i = 0; i < AQ_PATHS; i++)
        result->dots[i] = (AQDot){(double)i / (AQ_PATHS-1), .7, i % 2 ? AQRed : AQGreen};
    return true;
}

static uint64_t nowMS(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / NSEC_PER_MSEC;
}

static bool pull(AQChannel *reader, int request) {
    uint64_t start = nowMS();
    // Retry through process startup, coalesced pulls and scheduling delays.
    while (nowMS() - start < 5000) {
        if (notify_set_state(request,nowMS()) != NOTIFY_STATUS_OK ||
            notify_post(reader->request) != NOTIFY_STATUS_OK) return false;
        [NSThread sleepForTimeInterval:.033];
        AQDisplay result;
        if (!AQChannelRead(reader,start,nowMS(),&result)) continue;
        for (unsigned i = 0; i < AQ_PATHS; i++) {
            AQDot d = result.dots[i];
            if (d.color != (i % 2 ? AQRed : AQGreen) ||
                fabs(d.x-(double)i/(AQ_PATHS-1)) >= .001 || fabs(d.y-.7) >= .0005) return false;
        }
        return true;
    }
    return false;
}

static bool expires(AQChannel *c) {
    uint64_t begin = nowMS();
    while (nowMS() - begin < 3000) {
        [NSThread sleepForTimeInterval:.05];
        bool empty = true;
        for (unsigned i = 0; i < c->registered; ++i) {
            uint64_t word = 0;
            if (notify_get_state(c->tokens[i],&word) != NOTIFY_STATUS_OK) return false;
            if (word) empty = false;
        }
        if (empty) return true;
    }
    return false;
}

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        if (argc == 2) {
            session = @(argv[1]);
            alarm(20);
            AQStartPublisher(true);
            // The parent holds stdin open until the final pull.
            char ignored;
            while (read(STDIN_FILENO,&ignored,1) < 0 && errno == EINTR) {}
            return 0;
        }
        AQChannel reader = {0};
        int request;
        NSString *name = NSUUID.UUID.UUIDString;
        if (!AQChannelOpen(&reader,name.UTF8String) ||
            notify_register_check(reader.request,&request) != NOTIFY_STATUS_OK) return 2;
        NSTask *producer = [NSTask new];
        NSPipe *pipe = [NSPipe pipe];
        producer.executableURL = [NSURL fileURLWithPath:@(argv[0])];
        producer.arguments = @[name];
        producer.standardInput = pipe;
        NSError *error = nil;
        if (![producer launchAndReturnError:&error]) {
            NSLog(@"Failed to start display publisher %@",error);
            return 3;
        }
        bool first = pull(&reader,request);
        bool cleared = first && expires(&reader);
        bool fresh = cleared && pull(&reader,request);
        [pipe.fileHandleForWriting closeAndReturnError:&error];
        [producer waitUntilExit];
        notify_cancel(request);
        AQChannelClose(&reader);
        if (!fresh || producer.terminationStatus != 0) {
            fprintf(stderr,"Darwin display transfer failed (initial=%d, expiry=%d, resumed=%d, publisher=%d)\n",
                    first,cleared,fresh,producer.terminationStatus);
            return 4;
        }
        puts("Darwin two-process display: 12 markers, idle expiry and resumption passed");
        return 0;
    }
}
