#pragma once
#import "AQStore.h"

typedef enum {
    AQBadReport = 0, AQNoReserve, AQException, AQOverflow, AQSettingsError, AQWrongSource,
    AQRejectedRequest, AQLateClock, AQFaultCount
} AQFault;

void AQDiagnosticsStart(NSString *report, BOOL ready, BOOL active);
dispatch_queue_t AQWorker(void);
void AQReportFault(AQFault fault);
void AQReportPlan(const AQPlan *plan, bool debug);
void AQReportStart(AQLabel label, NSString *identifier);
void AQReportMode(bool enabled);
void AQReportScreen(void);
void AQReportPing(void);
