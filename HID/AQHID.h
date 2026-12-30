#pragma once
#include "AQEngine.h"
#include "AQFields.h"

typedef struct __IOHIDEvent *AQEvent;
typedef struct {
    uint32_t (*type)(AQEvent);
    intptr_t (*get)(AQEvent, uint32_t);
    double (*getFloat)(AQEvent, uint32_t);
    void (*set)(AQEvent, uint32_t, intptr_t);
    void (*setFloat)(AQEvent, uint32_t, double);
    uint64_t (*timestamp)(AQEvent);
    void (*setTime)(AQEvent, uint64_t);
    uint64_t (*senderID)(AQEvent);
    void (*setSenderID)(AQEvent, uint64_t);
    uint16_t (*phase)(AQEvent);
    void (*setPhase)(AQEvent, uint16_t);
    void (*remove)(AQEvent, AQEvent, uint32_t);
    // The platform wrapper validates the array and each object before exposing them.
    int (*children)(AQEvent, AQEvent *, unsigned);
} AQHID;

typedef enum { AQUnrelated, AQMalformed, AQScreen } AQReadResult;
typedef struct {
    AQInput input;
    AQEvent hand;
    AQEvent child[AQ_PATHS];
} AQRaw;

typedef struct {
    AQEvent hand;
    AQEvent child[AQ_PATHS];
    unsigned count;
} AQShell;

typedef struct { uint64_t cancel, begin, current, last; } AQTimes;
enum { AQExtraLimit = 3 };
typedef struct { const AQOutput *frame; uint64_t timestamp; } AQExtra;
typedef struct { unsigned count; AQExtra items[AQExtraLimit]; } AQBatch;
AQBatch AQExtras(const AQPlan *plan, const AQTimes *times, bool nativeReport);
unsigned AQReserveMinimum(unsigned size, unsigned admitting, unsigned cancelling);
bool AQSequence(const AQPlan *plan, uint64_t stamp, uint64_t last, uint64_t spacing, AQTimes *out);
AQReadResult AQDecode(const AQHID *api, AQEvent event, double ms, AQRaw *raw);
bool AQVolume(const AQHID *api, AQEvent event, bool *up, bool *pressed);
bool AQRewrite(const AQHID *api, const AQRaw *raw, const AQOutput *out);
bool AQPopulate(const AQHID *api, const AQShell *shell, const AQOutput *out,
                uint64_t sender, uint64_t timestamp);
