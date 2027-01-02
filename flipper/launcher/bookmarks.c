#include "bookmarks.h"
#include "store.h"
#include <core/memmgr_heap.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Alternate between two files. The last verified snapshot survives a failed write.
// The only stored data is a revision, up to 64 binary digests and a checksum.
enum { Capacity = 64, PerPage = 5, Width = SHA256_BLOCK_SIZE };
typedef struct {
    uint32_t revision;
    uint8_t hashes[Capacity][Width];
    uint8_t check[Width];
} Snapshot;
static const char* const slots[] = {FC_ROOT "/tv-apps.0", FC_ROOT "/tv-apps.1"};
static const char hex[] = "0123456789abcdef";

static bool decode(const char* text, uint8_t hash[Width]) {
    if(strlen(text) != Width * 2) return false;
    for(unsigned i = 0; i < Width; ++i) {
        const char* hi = strchr(hex, text[i * 2]);
        const char* lo = strchr(hex, text[i * 2 + 1]);
        if(!hi || !lo) return false;
        hash[i] = (hi - hex) * 16 + (lo - hex);
    }
    return true;
}

static void checksum(const Snapshot* s, size_t size, uint8_t check[Width]) {
    SHA256_CTX ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, (const uint8_t*)s, size - Width);
    sha256_final(&ctx, check);
}

typedef enum { Missing, Invalid, Failed, Valid } Result;

static Result load(Storage* storage, File* file, const char* path, Snapshot* s, unsigned* count) {
    FS_Error err = storage_common_stat(storage, path, NULL);
    if(err == FSE_NOT_EXIST) return Missing;
    if(err != FSE_OK) return Failed;
    Result result = Failed;
    if(storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        uint64_t size = storage_file_size(file);
        if(size < sizeof s->revision + Width || size > sizeof *s ||
           (size - sizeof s->revision) % Width) {
            result = Invalid;
        } else if(storage_file_read(file, s, size) == size &&
                  storage_file_get_error(file) == FSE_OK) {
            uint8_t check[Width];
            checksum(s, size, check);
            result =
                s->revision && !memcmp(check, (uint8_t*)s + size - Width, Width) ? Valid : Invalid;
            *count = (size - sizeof s->revision) / Width - 1;
        }
    }
    return storage_file_close(file) ? result : Failed;
}

// Read both slots with one reusable buffer. An I/O error must never cause us
// to overwrite a potentially newer snapshot. A torn snapshot can be ignored.
static bool latest(Storage* storage, File* file, Snapshot* s, unsigned* count, unsigned* next) {
    Result first = load(storage, file, slots[0], s, count);
    uint32_t revision = first == Valid ? s->revision : 0;
    Result second = load(storage, file, slots[1], s, count);
    if(first == Failed || second == Failed) return false;
    if(second == Valid && s->revision > revision) {
        *next = 0;
        return true;
    }
    if(first == Valid) {
        *next = 1;
        return load(storage, file, slots[0], s, count) == Valid && s->revision == revision;
    }
    if(first != Missing || second != Missing) return false;
    *next = 0;
    s->revision = *count = 0;
    return true;
}

static bool persist(Storage* storage, File* file, const char* path, Snapshot* s, unsigned count) {
    uint32_t revision = ++s->revision;
    if(!revision) return false;
    size_t size = sizeof s->revision + (count + 1) * Width;
    uint8_t check[Width];
    checksum(s, size, check);
    memcpy((uint8_t*)s + size - Width, check, Width);
    bool ok = storage_file_open(file, path, FSAM_WRITE, FSOM_CREATE_ALWAYS) &&
              storage_file_write(file, s, size) == size && storage_file_get_error(file) == FSE_OK &&
              storage_file_sync(file);
    if(!storage_file_close(file)) ok = false;
    unsigned actual;
    if(ok)
        ok = load(storage, file, path, s, &actual) == Valid && actual == count &&
             s->revision == revision && !memcmp(check, (uint8_t*)s + size - Width, Width);
    if(!ok) storage_common_remove(storage, path);
    return ok;
}

static void page_reply(char* out, const Snapshot* s, unsigned count, unsigned page) {
    unsigned first = page * PerPage;
    char* p = out + snprintf(out, FC_FRAME,
                             "{\"v\":1,\"type\":\"library\",\"status\":\"page\",\"page\":%u,"
                             "\"more\":%s,\"hashes\":[",
                             page, count > first + PerPage ? "true" : "false");
    for(unsigned i = first; i < count && i < first + PerPage; ++i) {
        if(i != first) *p++ = ',';
        *p++ = '"';
        for(unsigned j = 0; j < Width; ++j) {
            uint8_t b = s->hashes[i][j];
            *p++ = hex[b >> 4];
            *p++ = hex[b & 15];
        }
        *p++ = '"';
    }
    strcpy(p, "]}");
}

bool fc_bookmarks(Storage* storage, const FcJson* d, char reply[FC_FRAME]) {
    const FcNode* root = d->nodes + 1;
    const char* command = fc_str(fc_get(d, root, "command"));
    const char* text = fc_str(fc_get(d, root, "sha256"));
    bool list = !strcmp(command, "list"), save = !strcmp(command, "save");
    int64_t page = 0;
    uint8_t hash[Width];
    if(d->used != 12 || strcmp(fc_str(fc_get(d, root, "action")), "library")) return false;
    if(list) {
        if(!fc_number(fc_get(d, root, "page"), &page) || page < 0 || page > 65535) return false;
    } else if((!save && strcmp(command, "remove")) || !decode(text, hash)) {
        return false;
    }

    bool ok = false;
    if(memmgr_get_free_heap() > sizeof(Snapshot) + 4096 &&
       memmgr_heap_get_max_free_block() > sizeof(Snapshot) + 512 &&
       storage_simply_mkdir(storage, "/ext/apps_data") && storage_simply_mkdir(storage, FC_ROOT)) {
        Snapshot* s = malloc(sizeof *s);
        File* file = storage_file_alloc(storage);
        unsigned count, next;
        ok = s && file && latest(storage, file, s, &count, &next);
        if(ok && list) {
            page_reply(reply, s, count, page);
        } else if(ok) {
            unsigned i = 0;
            while(i < count && memcmp(s->hashes[i], hash, Width))
                ++i;
            if(save && i == count) {
                if(count == Capacity)
                    ok = false;
                else {
                    memcpy(s->hashes[count++], hash, Width);
                    ok = persist(storage, file, slots[next], s, count);
                }
            } else if(!save && i < count) {
                --count;
                if(i < count) memmove(s->hashes[i], s->hashes[i + 1], (count - i) * Width);
                ok = persist(storage, file, slots[next], s, count);
            }
        }
        if(file) storage_file_free(file);
        free(s);
    }
    if(!list)
        snprintf(reply, FC_FRAME,
                 "{\"v\":1,\"type\":\"library\",\"status\":\"%s\",\"sha256\":\"%s\"}",
                 !ok    ? "error"
                 : save ? "saved"
                        : "removed",
                 text);
    // A list has no digest to acknowledge. Let the TV time out rather than
    // sending an empty page that would falsely remove existing pins.
    return !list || ok;
}
