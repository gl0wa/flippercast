#pragma once
#include "flippercast.h"
#include "../vendor/sha256.h"

void fc_hash_finish(SHA256_CTX* ctx, char hex[65]);

typedef struct {
    uint32_t size;
    uint32_t sent;
    uint32_t since;
    bool ending;
    bool music;
    bool seekable;
    SHA256_CTX hash;
    char expected[65];
} FcTransfer;

typedef bool (*FcRead)(void* file, uint8_t* data, size_t count);
typedef bool (*FcSeek)(void* file, uint32_t offset);
bool fc_start_audio(FcTransfer* t, FcClient* c, uint32_t now, uint32_t size);
bool fc_audio_get(FcTransfer* t, FcClient* c, uint32_t now, const FcJson* request, FcSeek seek,
                  FcRead read, void* file);
bool fc_start(FcTransfer* t, FcClient* c, uint32_t now, uint32_t size, const char* hash);
bool fc_ack(FcTransfer* t, FcClient* c, uint32_t now, int64_t offset, FcRead read, void* file);
bool fc_complete(const FcTransfer* t);
