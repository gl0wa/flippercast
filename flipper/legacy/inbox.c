#include "inbox.h"
#include <core/memmgr_heap.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Exactly four scalar fields, including the version and message type.
static bool envelope(const FcJson* d, const char* type) {
    const FcNode* root = d->nodes + 1;
    int64_t v;
    return d->used == 10 && fc_number(fc_get(d, root, "v"), &v) && v == 1 &&
           !strcmp(fc_str(fc_get(d, root, "type")), type);
}

bool fc_offer(FcInbox* inbox, const FcJson* d, uint32_t now) {
    const FcNode* root = d->nodes + 1;
    const char* hash = fc_str(fc_get(d, root, "sha256"));
    int64_t n;
    // Replayed offers must not extend consent, change the hash or redirect a transfer.
    if(inbox->size || !envelope(d, "sd_offer") || strlen(hash) != 64 ||
       strspn(hash, "0123456789abcdef") != 64 || !fc_number(fc_get(d, root, "size"), &n) || n < 1 ||
       n > FC_PACKAGE_MAX)
        return false;
    *inbox = (FcInbox){.size = n, .offered = now};
    strcpy(inbox->sha, hash);
    return true;
}

bool fc_download(FcInbox* inbox, FcClient* c, uint8_t* buffer, size_t capacity, uint32_t now) {
    if(!inbox->size || inbox->bytes || !buffer || capacity < inbox->size) return false;
    inbox->bytes = buffer;
    inbox->requested = now;
    return fc_sd_get(c, inbox->sha, 0);
}

// Strict padded base64, including zero unused bits. Never exceed a single
// 240-byte reply or the remaining space in the approved package.
static size_t decode(const char* data, uint8_t* out, size_t remaining) {
    static const char base64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t length = strlen(data);
    if(!length || length % 4 || length > 320) return 0;
    size_t padding = (data[length - 1] == '=') + (data[length - 2] == '=');
    size_t count = length / 4 * 3 - padding;
    if(count > remaining) return 0;
    unsigned bits = 0, partial = 0;
    size_t used = 0;
    for(size_t i = 0; i < length - padding; i++) {
        const char* p = strchr(base64, data[i]);
        if(!p) return 0;
        partial = (partial << 6) | (unsigned)(p - base64);
        bits += 6;
        if(bits >= 8) {
            bits -= 8;
            out[used++] = (uint8_t)(partial >> bits);
            partial &= (1u << bits) - 1;
        }
    }
    return !partial && used == count ? count : 0;
}

bool fc_data(FcInbox* inbox, FcClient* c, const FcJson* d, uint32_t now) {
    const FcNode* root = d->nodes + 1;
    int64_t offset;
    if(!inbox->bytes || inbox->offset >= inbox->size || !envelope(d, "sd_data") ||
       !fc_number(fc_get(d, root, "offset"), &offset) || offset != inbox->offset)
        return false;
    size_t n = decode(fc_str(fc_get(d, root, "data")), inbox->bytes + inbox->offset,
                      inbox->size - inbox->offset);
    if(!n) return false;
    inbox->offset += n;
    inbox->requested = now;
    return inbox->offset == inbox->size || fc_sd_get(c, inbox->sha, inbox->offset);
}

bool fc_verify_offer(const FcInbox* inbox, FcPackage* pkg, char* scratch, size_t capacity) {
    if(!inbox->bytes || !inbox->size || inbox->offset != inbox->size || !scratch ||
       capacity <= inbox->size)
        return false;
    SHA256_CTX ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, inbox->bytes, inbox->size);
    fc_hash_finish(&ctx, pkg->sha);
    if(strcmp(pkg->sha, inbox->sha)) return false;
    // The parser edits its input. Preserve the exact bytes for SD verification.
    memcpy(scratch, inbox->bytes, inbox->size);
    scratch[inbox->size] = 0;
    FcJson doc;
    return fc_parse(&doc, scratch, inbox->size) && fc_package(&doc, pkg) && pkg->local;
}

// Rebind the review to the original bytes after the confirmation dialogs.
// Only the parser's freshly derived filename can become a filesystem path.
static bool reviewed(const FcInbox* inbox, const FcPackage* pkg, FcPackage* parsed) {
    size_t size = inbox->size;
    if(!inbox->bytes || !size || size > FC_PACKAGE_MAX || inbox->offset != size ||
       inbox->sha[64] || strspn(inbox->sha, "0123456789abcdef") != 64 || !pkg->local ||
       memcmp(pkg->sha, inbox->sha, sizeof pkg->sha) ||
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
