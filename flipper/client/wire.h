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

#define FC_AUDIO_CHUNK 276 // Include a SHA-256 and nine-digit offset within 511 bytes.
bool fc_audio_begin(FcClient* client, uint32_t size);
bool fc_audio_chunk(FcClient* client, uint32_t offset, const uint8_t* bytes, size_t count,
                    const char* hash);

// Append the UART terminator to a trusted, locally formatted TV response.
bool fc_reply(FcClient* client, char frame[FC_FRAME]);
