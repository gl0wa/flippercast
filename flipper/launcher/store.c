#include "store.h"
#include <string.h>
#include <stdio.h>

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

static bool store(Storage* storage, File* source, const uint8_t* bytes, const char* dest,
                  size_t size, const char* expected) {
    if(!size || size > FC_PACKAGE_MAX || storage_common_exists(storage, dest)) return false;
    File* file = storage_file_alloc(storage);
    bool ok = storage_file_open(file, FC_STAGE, FSAM_READ_WRITE, FSOM_CREATE_ALWAYS) &&
              (source ? storage_file_copy_to_file(source, file, size)
                      : storage_file_write(file, bytes, size) == size) &&
              storage_file_sync(file) && verify(file, size, expected);
    bool closed = storage_file_close(file);
    storage_file_free(file);
    if(!ok || !closed || storage_common_exists(storage, dest) ||
       storage_common_rename(storage, FC_STAGE, dest) != FSE_OK) {
        storage_common_remove(storage, FC_STAGE);
        return false;
    }
    return true;
}

bool fc_store(Storage* storage, File* source, const char* dest, size_t size, const char* expected) {
    return source && store(storage, source, NULL, dest, size, expected);
}

bool fc_store_bytes(Storage* storage, const uint8_t* bytes, const char* dest, size_t size,
                    const char* expected) {
    return bytes && store(storage, NULL, bytes, dest, size, expected);
}

bool fc_library(Storage* storage) {
    return storage_simply_mkdir(storage, "/ext/apps_data") &&
           storage_simply_mkdir(storage, FC_ROOT) && storage_simply_mkdir(storage, FC_LIBRARY);
}

FcSdResult fc_publish_offer(Storage* storage, const FcInbox* inbox, const FcPackage* pkg,
                            bool approved, bool current) {
    if(!approved) return FcRejectedResult;
    if(!current || !inbox->bytes || inbox->offset != inbox->size || strcmp(pkg->sha, inbox->sha) ||
       !pkg->local || !fc_library(storage))
        return FcFailedResult;
    char dest[sizeof FC_LIBRARY + FC_FILE_NAME + 2];
    snprintf(dest, sizeof dest, FC_LIBRARY "/%s", pkg->filename);
    return fc_store_bytes(storage, inbox->bytes, dest, inbox->size, inbox->sha) ? FcInstalledResult
                                                                                : FcFailedResult;
}
