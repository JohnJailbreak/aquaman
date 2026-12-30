#pragma once
#include "AQDisplay.h"

typedef struct {
    char request[96];
    int tokens[1 + AQDisplayPairs];
    unsigned registered, written;
} AQChannel;

// The caller owns the request token (dispatch in backboardd, check in SpringBoard).
bool AQChannelOpen(AQChannel *channel, const char *session);
void AQChannelClose(AQChannel *channel);
void AQChannelClear(AQChannel *channel);
bool AQChannelPublish(AQChannel *channel, const AQDisplayFrame *frame);
bool AQChannelRead(const AQChannel *channel, uint64_t since, uint64_t now, AQDisplay *out);
