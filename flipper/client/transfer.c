#include "transfer.h"
#include <string.h>

void fc_hash_finish(SHA256_CTX* ctx, char hex[65]) {
    const char* digits = "0123456789abcdef";
    uint8_t bytes[32];
    sha256_final(ctx, bytes);
    for(size_t i = 0; i < 32; i++) {
        hex[2 * i] = digits[bytes[i] >> 4];
        hex[2 * i + 1] = digits[bytes[i] & 15];
    }
    hex[64] = 0;
}

bool fc_start(FcTransfer* t, FcClient* c, uint32_t now, uint32_t size, const char* hash) {
    if(!fc_begin(c, size, hash)) return false;
    *t = (FcTransfer){.size = size, .since = now, .music = !hash};
    if(hash) strcpy(t->expected, hash);
    sha256_init(&t->hash);
    return true;
}

bool fc_ack(FcTransfer* t, FcClient* c, uint32_t now, int64_t offset, FcRead read, void* file) {
    if(!t->size || t->ending || offset != t->sent) return false;
    t->since = now;
    uint32_t n = t->size - t->sent;
    if(!n) {
        char hash[65];
        fc_hash_finish(&t->hash, hash);
        if(!t->music && strcmp(t->expected, hash)) return false;
        t->ending = true;
        return fc_end(c, t->music ? hash : NULL);
    }
    if(n > FC_CHUNK) n = FC_CHUNK;
    uint8_t bytes[FC_CHUNK];
    if(!read(file, bytes, n) || !fc_chunk(c, offset, bytes, n)) return false;
    sha256_update(&t->hash, bytes, n);
    t->sent += n;
    return true;
}

bool fc_complete(const FcTransfer* t) {
    return t->ending && t->sent == t->size && t->size > 0;
}
