#include "store.h"
#include <core/memmgr_heap.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static bool valid_hash(const char* hash) {
    if(!hash) return false;
    for(size_t i = 0; i < 64; ++i)
        if(!hash[i] || !strchr("0123456789abcdef", hash[i])) return false;
    return !hash[64];
}

static bool library_path(const char* path) {
    if(!path || strncmp(path, FC_LIBRARY "/", sizeof FC_LIBRARY)) return false;
    const char* name = path + sizeof FC_LIBRARY;
    size_t n = 0;
    while(n < FC_FILE_NAME && name[n]) {
        if(!strchr("abcdefghijklmnopqrstuvwxyz0123456789-.@", name[n])) return false;
        ++n;
    }
    return n > 9 && n < FC_FILE_NAME && name[0] != '.' && !strstr(name, "..") &&
           !strcmp(name + n - 9, ".fcp.json");
}

static bool read_exact(File* file, uint8_t* bytes, size_t n) {
    return storage_file_read(file, bytes, n) == n && storage_file_get_error(file) == FSE_OK;
}

static bool verify(File* file, size_t size, const char* expected) {
    if(storage_file_size(file) != size) return false;
    SHA256_CTX ctx;
    sha256_init(&ctx);
    uint8_t bytes[512];
    while(size) {
        size_t n = size > sizeof bytes ? sizeof bytes : size;
        if(!read_exact(file, bytes, n)) return false;
        sha256_update(&ctx, bytes, n);
        size -= n;
    }
    char hash[65];
    fc_hash_finish(&ctx, hash);
    return !strcmp(hash, expected);
}

static bool write_synced(File* file, File* source, const uint8_t* bytes, size_t size) {
    uint8_t buffer[512];
    while(size) {
        size_t n = size > sizeof buffer ? sizeof buffer : size;
        if(source && !read_exact(source, buffer, n)) return false;
        if(storage_file_write(file, source ? buffer : bytes, n) != n ||
           storage_file_get_error(file) != FSE_OK)
            return false;
        if(!source) bytes += n;
        size -= n;
    }
    return storage_file_sync(file);
}

// The firmware rename can overwrite an existing file and itself copies the bytes.
// Create exclusively instead, and check the actual library file after close.
static bool publish(Storage* storage, File* stage, const char* dest, size_t size,
                    const char* expected) {
    File* file = storage_file_alloc(storage);
    if(!file) return false;
    bool created = storage_file_open(file, dest, FSAM_WRITE, FSOM_CREATE_NEW);
    bool ok = created && write_synced(file, stage, NULL, size);
    if(!storage_file_close(file)) ok = false;
    if(ok) {
        ok = storage_file_open(file, dest, FSAM_READ, FSOM_OPEN_EXISTING) &&
             verify(file, size, expected);
        if(!storage_file_close(file)) ok = false;
    }
    storage_file_free(file);
    if(created && !ok) storage_common_remove(storage, dest);
    return ok;
}

static bool store(Storage* storage, File* source, const uint8_t* bytes, const char* dest,
                  size_t size, const char* expected) {
    if(!storage || !size || size > FC_PACKAGE_MAX || !valid_hash(expected) || !library_path(dest) ||
       storage_common_stat(storage, dest, NULL) != FSE_NOT_EXIST)
        return false;
    if(source && (storage_file_size(source) != size || !storage_file_seek(source, 0, true)))
        return false;

    File* stage = storage_file_alloc(storage);
    if(!stage) return false;
    bool opened = storage_file_open(stage, FC_STAGE, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    bool ok = opened && write_synced(stage, source, bytes, size);
    if(!storage_file_close(stage)) ok = false;
    if(ok) {
        ok = storage_file_open(stage, FC_STAGE, FSAM_READ, FSOM_OPEN_EXISTING) &&
             verify(stage, size, expected) && storage_file_seek(stage, 0, true) &&
             publish(storage, stage, dest, size, expected);
        // Once the library copy is verified, stage cleanup is best effort.
        storage_file_close(stage);
    }
    storage_file_free(stage);
    if(opened) storage_common_remove(storage, FC_STAGE);
    return ok;
}

bool fc_store(Storage* storage, File* source, const char* dest, size_t size, const char* expected) {
    return source && store(storage, source, NULL, dest, size, expected);
}

bool fc_store_bytes(Storage* storage, const uint8_t* bytes, const char* dest, size_t size,
                    const char* expected) {
    return bytes && store(storage, NULL, bytes, dest, size, expected);
}

bool fc_library(Storage* storage) {
    return storage && storage_simply_mkdir(storage, "/ext/apps_data") &&
           storage_simply_mkdir(storage, FC_ROOT) && storage_simply_mkdir(storage, FC_LIBRARY);
}

// Rebind the review to the original bytes after the confirmation dialogs.
// Only the parser's freshly derived filename can become a filesystem path.
static bool reviewed(const FcInbox* inbox, const FcPackage* pkg, FcPackage* parsed) {
    size_t size = inbox->size;
    if(!inbox->bytes || !size || size > FC_PACKAGE_MAX || inbox->offset != size ||
       !valid_hash(inbox->sha) || !pkg->local || memcmp(pkg->sha, inbox->sha, sizeof pkg->sha) ||
       size + 512 > memmgr_heap_get_max_free_block() || size + 6000 > memmgr_get_free_heap())
        return false;
    char* scratch = malloc(size + 1);
    if(!scratch) return false;
    bool valid = fc_verify_offer(inbox, parsed, scratch, size + 1);
    free(scratch);
    return valid && !strncmp(parsed->id, pkg->id, sizeof pkg->id) &&
           !strncmp(parsed->version, pkg->version, sizeof pkg->version) &&
           !strncmp(parsed->name, pkg->name, sizeof pkg->name) &&
           !strncmp(parsed->source, pkg->source, sizeof pkg->source) &&
           !strncmp(parsed->permissions, pkg->permissions, sizeof pkg->permissions) &&
           !strncmp(parsed->filename, pkg->filename, sizeof pkg->filename) &&
           parsed->hybrid == pkg->hybrid;
}

FcSdResult fc_publish_offer(Storage* storage, const FcInbox* inbox, const FcPackage* pkg,
                            bool approved, bool current) {
    if(!approved) return FcRejectedResult;
    FcPackage parsed;
    if(!current || !storage || !inbox || !pkg || !reviewed(inbox, pkg, &parsed) ||
       !fc_library(storage))
        return FcFailedResult;
    char dest[sizeof FC_LIBRARY + FC_FILE_NAME];
    snprintf(dest, sizeof dest, FC_LIBRARY "/%s", parsed.filename);
    return fc_store_bytes(storage, inbox->bytes, dest, inbox->size, parsed.sha) ? FcInstalledResult
                                                                                : FcFailedResult;
}
