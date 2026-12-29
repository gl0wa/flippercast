#include "../launcher/store.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static enum { NoFault, Open, Partial, Sync, Corrupt, Read, Close, Rename } fault;
static char dest[240] = FC_LIBRARY "/fixture.fcp.json";
static unsigned mkdir_calls;
bool storage_simply_mkdir(Storage* s, const char* path) {
    assert(s && path);
    ++mkdir_calls;
    return true;
}
bool storage_common_exists(Storage* s, const char* name) {
    assert(!strcmp(name, dest));
    return s->published;
}
File* storage_file_alloc(Storage* s) {
    return &s->stage;
}
bool storage_file_open(File* f, const char* name, int mode, int how) {
    assert(!strcmp(name, FC_STAGE) && mode == FSAM_READ_WRITE && how == FSOM_CREATE_ALWAYS);
    *f = (File){.opened = true};
    return fault != Open;
}
bool storage_file_copy_to_file(File* source, File* out, size_t n) {
    assert(out->opened && source->size >= n);
    out->size = fault == Partial ? n / 2 : n;
    memcpy(out->data, source->data, out->size);
    out->offset = out->size;
    return fault != Partial;
}
size_t storage_file_write(File* f, const void* bytes, size_t size) {
    assert(f->opened && sizeof f->data >= size);
    f->size = fault == Partial ? size / 2 : size;
    memcpy(f->data, bytes, f->size);
    f->offset = f->size;
    return f->size;
}
bool storage_file_sync(File* f) {
    if(fault == Corrupt) f->data[0] ^= 1;
    return fault != Sync;
}
size_t storage_file_size(File* f) {
    return f->size;
}
bool storage_file_seek(File* f, size_t n, bool absolute) {
    assert(absolute);
    f->offset = n;
    return true;
}
size_t storage_file_read(File* f, void* data, size_t n) {
    if(fault == Read || n > f->size - f->offset) return 0;
    memcpy(data, f->data + f->offset, n);
    f->offset += n;
    return n;
}
bool storage_file_close(File* f) {
    assert(f->opened);
    f->opened = false;
    return fault != Close;
}
void storage_file_free(File* f) {
    assert(!f->opened);
}
int storage_common_rename(Storage* s, const char* old, const char* name) {
    assert(!s->stage.opened && !strcmp(old, FC_STAGE) && !strcmp(name, dest));
    if(fault == Rename) return -1;
    s->published = true;
    return FSE_OK;
}
int storage_common_remove(Storage* s, const char* name) {
    assert(!strcmp(name, FC_STAGE));
    s->stage.size = 0;
    return FSE_OK;
}

void test_store(void) {
    Storage s = {0};
    File source = {.size = 945};
    SHA256_CTX hash;
    char expected[65];
    sha256_init(&hash);
    sha256_update(&hash, source.data, source.size);
    fc_hash_finish(&hash, expected);
    for(fault = Open; fault <= Rename; fault++) {
        assert(!fc_store(&s, &source, dest, source.size, expected));
        assert(!s.published && !s.stage.opened && !s.stage.size);
        assert(!fc_store_bytes(&s, source.data, dest, source.size, expected));
        assert(!s.published && !s.stage.opened && !s.stage.size);
    }
    fault = NoFault;
    s.stage.size = 998; // interrupted earlier install
    assert(fc_store(&s, &source, dest, source.size, expected));
    assert(s.published && s.stage.size == source.size);
    assert(!fc_store(&s, &source, dest, source.size, expected));
    assert(s.published);
    assert(!fc_store_bytes(&s, source.data, dest, source.size, expected));
    s.published = false;
    assert(fc_store_bytes(&s, source.data, dest, source.size, expected));
    assert(s.published && !memcmp(s.stage.data, source.data, source.size));
    FcPackage pkg = {.local = true, .filename = "demo.fcp.json"};
    FcInbox offer = {.bytes = source.data, .size = source.size, .offset = source.size};
    strcpy(offer.sha, expected);
    strcpy(pkg.sha, expected);
    s = (Storage){0};
    strcpy(dest, FC_LIBRARY "/demo.fcp.json");
    assert(fc_publish_offer(&s, &offer, &pkg, false, true) == FcRejectedResult);
    assert(fc_publish_offer(&s, &offer, &pkg, true, false) == FcFailedResult);
    assert(!mkdir_calls && !s.stage.size && !s.published);
    assert(fc_publish_offer(&s, &offer, &pkg, true, true) == FcInstalledResult);
    assert(mkdir_calls == 3 && s.published);
    puts("SD staging and failure recovery tests passed");
}
