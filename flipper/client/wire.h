#pragma once
#include "flippercast.h"
typedef struct {
    char line[FC_FRAME];
    size_t used;
    uint32_t dropped;
    bool discard;
    FcJson event;
} FcReceiver;

bool fc_receive(FcReceiver* rx, uint8_t byte);
bool fc_write(FcClient* client, const char* line, size_t size);
