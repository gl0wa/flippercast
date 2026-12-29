#pragma once
#include "../client/flippercast.h"
#include "package.h"

typedef struct {
    uint32_t size;
    uint32_t sent;
    uint32_t since;
    bool ending;
    bool music;
    SHA256_CTX hash;
    char expected[65];
} FcTransfer;

typedef bool (*FcRead)(void* file, uint8_t* data, size_t count);
bool fc_start(FcTransfer* t, FcClient* c, uint32_t now, uint32_t size, const char* hash);
bool fc_ack(FcTransfer* t, FcClient* c, uint32_t now, int64_t offset, FcRead read, void* file);
bool fc_complete(const FcTransfer* t);
