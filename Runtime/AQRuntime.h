#pragma once
#import "AQIO.h"
#import "AQDiagnostics.h"

@class BKHIDSystem;
typedef long long (*AQOriginal)(BKHIDSystem *__unsafe_unretained, SEL, AQEvent *, id, id);
bool AQStartup(void);
void AQListen(bool initialized);
long long AQRoute(id system, SEL selector, AQEvent *reference, id sender, id dispatcher, AQOriginal original);
