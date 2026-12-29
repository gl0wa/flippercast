#include "inbox.h"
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
