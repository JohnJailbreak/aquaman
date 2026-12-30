#include "AQChannel.h"
#include <notify.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Minimal in-process fake. Multiple registration tokens can refer to one name.
enum { Slots = 32 };
static struct {
    char name[112];
    uint64_t state;
    unsigned refs;
} names[Slots];
static int next, tokens[Slots];
static int failRegistration = -1, failSet = -1, failGet = -1, race = -1;
static unsigned writes;

uint32_t notify_register_check(const char *name, int *token) {
    assert(next < Slots);
    if (next == failRegistration) return 1;
    for (int n = 1; n < Slots; ++n) {
        if (names[n].refs && strcmp(names[n].name,name)) continue;
        assert(strlen(name) < sizeof names[n].name);
        strcpy(names[n].name,name);
        ++names[n].refs;
        tokens[next] = n;
        *token = next++;
        return NOTIFY_STATUS_OK;
    }
    return 1;
}

static int slot(int token) {
    assert(token >= 0 && token < next && tokens[token] > 0 && names[tokens[token]].refs);
    return tokens[token];
}

uint32_t notify_cancel(int token) {
    int n = slot(token);
    if (!--names[n].refs) assert(!names[n].state);
    tokens[token] = 0;
    return 0;
}

uint32_t notify_set_state(int token, uint64_t value) {
    if (token == failSet) { failSet = -1; return 1; }
    writes++;
    names[slot(token)].state = value;
    return 0;
}

uint32_t notify_get_state(int token, uint64_t *value) {
    if (token == failGet) return 1;
    int n = slot(token);
    *value = names[n].state;
    if (race == token) names[n].state++;
    return 0;
}

static void cleared(void) {
    for (int n = 0; n < Slots; n++) assert(!names[n].state);
}

int main(void) {
    const char *uuid = "01234567-89AB-CDEF-0123-456789ABCDEF";
    AQChannel producer = {0}, viewer = {0}, other = {0};
    AQDisplay input = {.dots={{0,.124,AQRed}, {1,.990,AQGreen}, {.35,.8,AQGreen}}}, out;
    AQDisplayFrame frame = AQPackDisplay(&input,1050);
    assert(!AQChannelRead(&viewer,0,1060,&out));
    assert(!AQChannelPublish(&producer,&frame));
    assert(!AQChannelOpen(&producer,NULL) && !AQChannelOpen(&producer,"1"));
    assert(!AQChannelOpen(&producer,"01234567-89AB-CDEF-0123-456789ABCDEZ"));
    for (int i = 0; i <= AQDisplayPairs; ++i) {
        failRegistration = i;
        assert(!AQChannelOpen(&producer,uuid) && !producer.registered);
        for (int n = 0; n < Slots; ++n) assert(!names[n].refs);
        next = 0;
    }
    failRegistration = -1;
    assert(AQChannelOpen(&viewer,uuid) && AQChannelOpen(&producer,uuid));
    assert(AQChannelOpen(&other,"12345678-90AB-CDEF-1234-567890ABCDEF"));
    assert(!strcmp(producer.request,viewer.request) && strcmp(producer.request,other.request));
    writes = 0;
    assert(AQChannelPublish(&producer,&frame));
    assert(writes == 3 && AQChannelRead(&viewer,1000,1060,&out));
    assert(out.dots[0].color == AQRed && out.dots[1].color == AQGreen && out.dots[2].color == AQGreen);
    assert(!AQChannelRead(&other,1000,1060,&out) && !out.dots[0].color);
    assert(!AQChannelRead(&viewer,1000,1250,&out));
    failGet = viewer.tokens[1];
    assert(!AQChannelRead(&viewer,1000,1060,&out) && !out.dots[2].color);
    failGet = -1;
    race = viewer.tokens[0];
    assert(!AQChannelRead(&viewer,1000,1060,&out));
    race = -1;
    for (int i = 0; i <= 2; ++i) {
        failSet = producer.tokens[i];
        assert(!AQChannelPublish(&producer,&frame));
        cleared();
        assert(!AQChannelRead(&viewer,1000,1060,&out));
    }
    assert(AQChannelPublish(&producer,&frame));
    AQDisplayFrame empty = AQPackDisplay(&(AQDisplay){0},1100);
    assert(AQChannelPublish(&producer,&empty));
    for (int i = 1; i <= AQDisplayPairs; ++i) assert(!names[slot(viewer.tokens[i])].state);
    writes = 0;
    assert(AQChannelPublish(&producer,&empty) && writes == 1);
    assert(AQChannelRead(&viewer,1000,1101,&out) && !out.dots[0].color);
    assert(AQChannelPublish(&producer,&frame));
    AQChannelClose(&producer);
    cleared();
    assert(!AQChannelRead(&viewer,1000,1102,&out));
    AQChannelClose(&viewer);
    AQChannelClose(&other);
    AQChannelClose(&other);
    for (int n = 0; n < Slots; ++n) assert(!names[n].refs);
    puts("Display channel: isolation, disconnect, race and partial failures passed");
    return 0;
}
