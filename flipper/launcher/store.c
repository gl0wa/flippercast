#include "store.h"
#include <string.h>

static bool verify(File* file, size_t size, const char* expected) {
    if(storage_file_size(file) != size || !storage_file_seek(file, 0, true)) return false;
    SHA256_CTX ctx;
    sha256_init(&ctx);
    uint8_t bytes[512];
    while(size) {
        size_t n = size > sizeof bytes ? sizeof bytes : size;
        if(storage_file_read(file, bytes, n) != n) return false;
        sha256_update(&ctx, bytes, n);
        size -= n;
    }
    char hash[65];
    fc_hash_finish(&ctx, hash);
    return !strcmp(hash, expected);
}

bool fc_store(Storage* storage, File* source, const char* dest, size_t size, const char* expected) {
    if(!size || size > FC_PACKAGE_MAX || storage_common_exists(storage, dest)) return false;
    File* file = storage_file_alloc(storage);
    bool ok = storage_file_open(file, FC_STAGE, FSAM_READ_WRITE, FSOM_CREATE_ALWAYS) &&
              storage_file_copy_to_file(source, file, size) && storage_file_sync(file) &&
              verify(file, size, expected);
    bool closed = storage_file_close(file);
    storage_file_free(file);
    if(!ok || !closed || storage_common_exists(storage, dest) ||
       storage_common_rename(storage, FC_STAGE, dest) != FSE_OK) {
        storage_common_remove(storage, FC_STAGE);
        return false;
    }
    return true;
}
