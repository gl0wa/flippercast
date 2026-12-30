#include "transfer.h"
#include "wire.h"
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

bool fc_start_audio(FcTransfer* t, FcClient* c, uint32_t now, uint32_t size) {
    if(!fc_audio_begin(c, size)) return false;
    *t = (FcTransfer){.size = size, .since = now, .music = true, .seekable = true};
    return true;
}

bool fc_audio_get(FcTransfer* t, FcClient* c, uint32_t now, const FcJson* request, FcSeek seek,
                  FcRead read, void* file) {
    const FcNode* root = request->nodes + 1;
    int64_t offset, count;
    // Exactly four scalar fields. Only the already approved, open file can be read.
    if(!t->seekable || !t->music || t->ending || request->used != 10 ||
       strcmp(fc_str(fc_get(request, root, "type")), "audio_get") ||
       !fc_number(fc_get(request, root, "offset"), &offset) || offset < 0 || offset >= t->size ||
       !fc_number(fc_get(request, root, "count"), &count) || count < 1 || count > FC_AUDIO_CHUNK ||
       count > t->size - offset)
        return false;
    uint8_t bytes[FC_AUDIO_CHUNK];
    if((offset != t->sent && !seek(file, offset)) || !read(file, bytes, count)) return false;
    char hash[65];
    sha256_init(&t->hash);
    sha256_update(&t->hash, bytes, count);
    fc_hash_finish(&t->hash, hash);
    if(!fc_audio_chunk(c, offset, bytes, count, hash)) return false;
    t->sent = offset + count;
    t->since = now;
    return true;
}

bool fc_ack(FcTransfer* t, FcClient* c, uint32_t now, int64_t offset, FcRead read, void* file) {
    if(!t->size || t->ending || offset != t->sent) return false;
    if(t->seekable) {
        // Older bridges ignore "seek" and issue an initial sequential ACK.
        if(t->sent) return false;
        t->seekable = false;
        sha256_init(&t->hash);
    }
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
