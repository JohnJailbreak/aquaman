#import "AQRuntime.h"

%group ScreenRouting
%hook BKHIDSystem

- (long long)processEvent:(AQEvent *)event sender:(id)sender dispatcher:(id)dispatcher {
    return AQRoute(self, _cmd, event, sender, dispatcher, &%orig);
}

%end
%end

%ctor {
    @autoreleasepool {
        @try {
            bool initialized = false;
            @try {
                if (AQStartup()) {
                    %init(ScreenRouting);
                    initialized = true;
                }
            } @catch (NSException *exception) { (void)exception; }
            AQListen(initialized);
        } @catch (NSException *exception) {
            (void)exception;
            AQReportFault(AQException);
        }
    }
}
