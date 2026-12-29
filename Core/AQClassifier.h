#pragma once
#include "AQEngine.h"

void AQObserve(AQTrack *t, const AQPoint *p, double ms);
void AQRemember(AQEngine *e, AQTrack *t, unsigned rule, double now);
unsigned AQNearby(const AQEngine *e, const AQPoint *p, double now);
void AQArrive(AQEngine *e, double now);
typedef enum { AQWait, AQAdmit, AQReject } AQDecision;
AQDecision AQJudge(AQEngine *e, AQTrack *t, double now, bool lifted);
