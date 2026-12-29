#pragma once
#import <Foundation/Foundation.h>
#include "AQHID.h"

extern AQHID AQSystemHID;
bool AQResolveIO(NSMutableString *report);
bool AQIOValid(AQEvent event);
bool AQTakeShell(unsigned count, AQShell *shell);
void AQReleaseShell(AQShell *shell);
