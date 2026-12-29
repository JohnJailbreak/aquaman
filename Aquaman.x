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
        if (AQStartup()) {
            %init(ScreenRouting);
            AQListen();
        }
    }
}
