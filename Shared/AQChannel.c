#include "AQChannel.h"
#include "AQNames.h"
#include <notify.h>
#include <stdio.h>
#include <string.h>

// Only the per-session UUID appears in a name. Point values live in notifyd's
// volatile 64-bit state slots. The header is the commit marker for a snapshot.
enum { TokenCount = 1 + AQDisplayPairs, PairMask = (1u << AQDisplayPairs) - 1 };

void AQChannelClear(AQChannel *c) {
    for (unsigned i = 0; i < c->registered; i++) notify_set_state(c->tokens[i],0);
    c->written = 0;
}

void AQChannelClose(AQChannel *c) {
    AQChannelClear(c);
    for (unsigned i = 0; i < c->registered; i++) notify_cancel(c->tokens[i]);
    *c = (AQChannel){0};
}

bool AQChannelOpen(AQChannel *c, const char *session) {
    AQChannelClose(c);
    if (!session || strlen(session) != 36) return false;
    for (unsigned i = 0; i < 36; ++i) {
        bool hyphen = i == 8 || i == 13 || i == 18 || i == 23;
        if (hyphen ? session[i] != '-' : !strchr("0123456789ABCDEFabcdef",session[i])) return false;
    }
    snprintf(c->request,sizeof c->request,AQ_DOMAIN ".live.%s",session);
    for (unsigned i = 0; i < TokenCount; ++i) {
        char name[112];
        snprintf(name,sizeof name,"%s.%u",c->request,i);
        if (notify_register_check(name,&c->tokens[i]) != NOTIFY_STATUS_OK) {
            AQChannelClose(c);
            return false;
        }
        ++c->registered;
    }
    return true;
}

bool AQChannelPublish(AQChannel *c, const AQDisplayFrame *frame) {
    if (c->registered != TokenCount) return false;
    unsigned mask = (unsigned)(frame->header & PairMask);
    for (unsigned i = 0; i < AQDisplayPairs; ++i) {
        if (!((mask | c->written) & (1u << i))) continue;
        if (notify_set_state(c->tokens[1+i],frame->pairs[i]) != NOTIFY_STATUS_OK) goto fail;
    }
    if (notify_set_state(c->tokens[0],frame->header) != NOTIFY_STATUS_OK) goto fail;
    c->written = mask;
    return true;
fail:
    AQChannelClear(c);
    return false;
}

bool AQChannelRead(const AQChannel *c, uint64_t since, uint64_t now, AQDisplay *out) {
    AQDisplayFrame frame = {0};
    *out = (AQDisplay){0};
    if (c->registered != TokenCount ||
        notify_get_state(c->tokens[0],&frame.header) != NOTIFY_STATUS_OK) return false;
    if (!(frame.header & PairMask)) return AQUnpackDisplay(&frame,since,now,out);
    for (unsigned i = 0; i < AQDisplayPairs; ++i) {
        if (!(frame.header & (1u << i))) continue;
        if (notify_get_state(c->tokens[1+i],&frame.pairs[i]) != NOTIFY_STATUS_OK) return false;
    }
    uint64_t after = 0;
    if (notify_get_state(c->tokens[0],&after) != NOTIFY_STATUS_OK || after != frame.header) return false;
    return AQUnpackDisplay(&frame,since,now,out);
}
