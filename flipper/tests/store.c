#include "../launcher/store.h"
#include "../example/demo.h"
#include <core/memmgr_heap.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Model persistent SD contents independently of file handles. Open failures
// must be closed too, including a failed exclusive create on a late duplicate.
typedef struct {
    uint8_t bytes[FC_PACKAGE_MAX];
    size_t size;
    bool exists;
} Entry;

typedef enum { Source, StageWrite, StageRead, FinalWrite, FinalRead } Phase;
typedef enum {
    None,
    Stat,
    Alloc,
    Open,
    Short,
    IoError,
    Sync,
    Close,
    Seek,
    Size,
    Corrupt,
    CopyRead,
    LateDuplicate
} Fault;

struct Storage {
    Entry stage, final;
    unsigned handles, mkdir_calls, stat_calls, creates, removes;
    Phase phase;
    Fault fault;
    bool fail_cleanup;
    unsigned fail_mkdir;
};

struct File {
    Storage* storage;
    Entry* entry;
    Phase phase;
    size_t offset;
    bool needs_close;
    FS_Error error;
};

static char dest[sizeof FC_LIBRARY + FC_FILE_NAME];
static size_t free_heap = 65536;

size_t memmgr_heap_get_max_free_block(void) {
    return free_heap;
}

size_t memmgr_get_free_heap(void) {
    return free_heap;
}

bool storage_simply_mkdir(Storage* s, const char* path) {
    const char* dirs[] = {"/ext/apps_data", FC_ROOT, FC_LIBRARY};
    assert(!strcmp(path, dirs[s->mkdir_calls % 3]));
    return ++s->mkdir_calls != s->fail_mkdir;
}

FS_Error storage_common_stat(Storage* s, const char* path, FileInfo* info) {
    assert(!strcmp(path, dest) && !info);
    ++s->stat_calls;
    if(s->fault == Stat) return FSE_NOT_READY;
    return s->final.exists ? FSE_OK : FSE_NOT_EXIST;
}

File* storage_file_alloc(Storage* s) {
    if(s->fault == Alloc && s->phase == (s->handles ? FinalWrite : StageWrite)) return NULL;
    ++s->handles;
    File* file = calloc(1, sizeof *file);
    assert(file);
    file->storage = s;
    return file;
}

static bool fail(File* f, Fault fault) {
    return f->storage->phase == f->phase && f->storage->fault == fault;
}

static void existing(Entry* entry) {
    memcpy(entry->bytes, "old", 3);
    entry->size = 3;
    entry->exists = true;
}

static void unchanged(const Entry* entry) {
    assert(entry->exists && entry->size == 3 && !memcmp(entry->bytes, "old", 3));
}

bool storage_file_open(File* f, const char* path, FS_AccessMode mode, FS_OpenMode how) {
    Storage* s = f->storage;
    bool stage = !strcmp(path, FC_STAGE);
    bool write = mode == FSAM_WRITE;
    assert(!f->needs_close && (stage || !strcmp(path, dest)));
    assert(how == (write ? (stage ? FSOM_CREATE_ALWAYS : FSOM_CREATE_NEW) : FSOM_OPEN_EXISTING));
    f->phase = stage ? (write ? StageWrite : StageRead) : (write ? FinalWrite : FinalRead);
    f->needs_close = true;
    f->offset = 0;
    f->error = FSE_OK;
    Entry* entry = stage ? &s->stage : &s->final;
    if(fail(f, Open)) return false;
    if(fail(f, LateDuplicate)) existing(entry);
    if(write) {
        if(how == FSOM_CREATE_NEW && entry->exists) return false;
        entry->exists = true;
        entry->size = 0;
        ++s->creates;
    } else {
        assert(entry->exists);
        if(fail(f, Corrupt)) entry->bytes[entry->size - 1] ^= 1;
    }
    f->entry = entry;
    return true;
}

bool storage_file_close(File* f) {
    assert(f->needs_close && f->phase != Source);
    f->needs_close = false;
    f->entry = NULL;
    return !fail(f, Close);
}

void storage_file_free(File* f) {
    assert(!f->needs_close && f->storage->handles);
    --f->storage->handles;
    free(f);
}

FS_Error storage_file_get_error(File* f) {
    return f->error;
}

bool storage_file_sync(File* f) {
    assert(f->entry && (f->phase == StageWrite || f->phase == FinalWrite));
    return !fail(f, Sync);
}

uint64_t storage_file_size(File* f) {
    return f->entry->size + fail(f, Size);
}

bool storage_file_seek(File* f, uint32_t offset, bool absolute) {
    assert(absolute && !offset && f->entry);
    if(fail(f, Seek)) return false;
    f->offset = offset;
    if(fail(f, CopyRead)) f->entry->bytes[0] ^= 1; // changed after stage verification
    return true;
}

size_t storage_file_read(File* f, void* data, size_t n) {
    assert(f->entry && f->offset + n <= f->entry->size);
    if(f->offset && fail(f, Short)) --n;
    f->error = fail(f, IoError) ? FSE_NOT_READY : FSE_OK;
    memcpy(data, f->entry->bytes + f->offset, n);
    f->offset += n;
    return n;
}

size_t storage_file_write(File* f, const void* data, size_t n) {
    assert(f->entry && f->offset + n <= sizeof f->entry->bytes);
    if(f->offset && fail(f, Short)) --n;
    f->error = fail(f, IoError) ? FSE_NOT_READY : FSE_OK;
    memcpy(f->entry->bytes + f->offset, data, n);
    f->offset += n;
    f->entry->size = f->offset;
    return n;
}

FS_Error storage_common_remove(Storage* s, const char* path) {
    bool stage = !strcmp(path, FC_STAGE);
    assert(stage || !strcmp(path, dest));
    Entry* entry = stage ? &s->stage : &s->final;
    assert(entry->exists);
    ++s->removes;
    if(s->fail_cleanup) return FSE_NOT_READY;
    entry->exists = false;
    return FSE_OK;
}

static void digest(const Entry* input, char expected[65]) {
    SHA256_CTX hash;
    sha256_init(&hash);
    sha256_update(&hash, input->bytes, input->size);
    fc_hash_finish(&hash, expected);
}

static bool install(File* source, bool from_file, const char* expected) {
    Entry* input = source->entry;
    Storage* s = source->storage;
    bool ok = from_file ? fc_store(s, source, dest, input->size, expected)
                        : fc_store_bytes(s, input->bytes, dest, input->size, expected);
    assert(!s->handles && source->entry == input);
    if(ok) {
        assert(s->final.exists && s->final.size == input->size);
        assert(!memcmp(s->final.bytes, input->bytes, input->size));
    }
    return ok;
}

static void failures(bool from_file) {
    Entry input = {.size = 1537};
    for(size_t i = 0; i < input.size; ++i)
        input.bytes[i] = (uint8_t)(i * 13 + i / 256);
    char expected[65];
    digest(&input, expected);
    strcpy(dest, FC_LIBRARY "/fixture.fcp.json");
    const struct {
        Phase phase;
        Fault fault;
    } cases[] = {
        {Source, Seek},        {Source, Size},        {Source, Short},      {Source, IoError},
        {StageWrite, Stat},    {StageWrite, Alloc},   {StageWrite, Open},   {StageWrite, Short},
        {StageWrite, IoError}, {StageWrite, Sync},    {StageWrite, Close},  {StageRead, Open},
        {StageRead, Size},     {StageRead, Short},    {StageRead, IoError}, {StageRead, Corrupt},
        {StageRead, Seek},     {StageRead, CopyRead}, {FinalWrite, Alloc},  {FinalWrite, Open},
        {FinalWrite, Short},   {FinalWrite, IoError}, {FinalWrite, Sync},   {FinalWrite, Close},
        {FinalRead, Open},     {FinalRead, Size},     {FinalRead, Short},   {FinalRead, IoError},
        {FinalRead, Corrupt},  {FinalRead, Close},
    };
    for(size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        if(!from_file && cases[i].phase == Source) continue;
        Storage s = {.phase = cases[i].phase, .fault = cases[i].fault};
        File source = {.storage = &s, .entry = &input};
        assert(!install(&source, from_file, expected));
        assert(!s.final.exists && !s.stage.exists);
        if(s.phase < FinalWrite && s.fault != CopyRead) assert(s.creates < 2);
        s.fault = None;
        // Retry with the same source, including after a partial read.
        assert(install(&source, from_file, expected));
        assert(!s.stage.exists);
        unsigned creates = s.creates, removes = s.removes;
        assert(!install(&source, from_file, expected));
        assert(s.creates == creates && s.removes == removes && s.final.exists);
        assert(!memcmp(s.final.bytes, input.bytes, input.size));
    }

    Storage s = {.phase = FinalWrite, .fault = LateDuplicate};
    File source = {.storage = &s, .entry = &input};
    assert(!install(&source, from_file, expected));
    unchanged(&s.final);
    assert(!s.stage.exists);

    s = (Storage){.phase = StageWrite, .fault = Short, .fail_cleanup = true};
    assert(!install(&source, from_file, expected));
    assert(s.stage.exists && s.stage.size && !s.final.exists);
    s.fault = None;
    s.fail_cleanup = false;
    s.stage.size = FC_PACKAGE_MAX; // stale longer stage must be truncated
    assert(install(&source, from_file, expected) && !s.stage.exists);

    s = (Storage){.phase = FinalWrite, .fault = Short, .fail_cleanup = true};
    assert(!install(&source, from_file, expected));
    assert(s.final.exists && s.final.size && s.final.size < input.size);
    size_t partial = s.final.size;
    s.fault = None;
    s.fail_cleanup = false;
    assert(!install(&source, from_file, expected)); // cannot establish ownership on retry
    assert(s.final.exists && s.final.size == partial && s.creates == 2);
    assert(!memcmp(s.final.bytes, input.bytes, partial));

    // Cleanup trouble after verification must not turn a successful install
    // into a failed result or permit a second install to replace it.
    s = (Storage){.phase = StageRead, .fault = Close, .fail_cleanup = true};
    assert(install(&source, from_file, expected));
    assert(s.stage.exists && s.final.exists);
    assert(!install(&source, from_file, expected) && s.creates == 2);

    s = (Storage){0};
    input.bytes[input.size - 1] ^= 1;
    assert(!install(&source, from_file, expected));
    assert(!s.stage.exists && !s.final.exists && s.creates == 1);
}

static void offers(void) {
    Entry input = {.size = FC_PACKAGE_MAX};
    memset(input.bytes, ' ', input.size);
    memcpy(input.bytes, demo, sizeof demo - 1);
    FcInbox offer = {.bytes = input.bytes, .size = input.size, .offset = input.size};
    digest(&input, offer.sha);
    char scratch[FC_PACKAGE_MAX + 1];
    FcPackage pkg = {0};
    assert(fc_verify_offer(&offer, &pkg, scratch, sizeof scratch));
    snprintf(dest, sizeof dest, FC_LIBRARY "/%s", pkg.filename);
    Storage s = {0};
    assert(fc_publish_offer(&s, &offer, &pkg, false, true) == FcRejectedResult);
    assert(fc_publish_offer(&s, &offer, &pkg, true, false) == FcFailedResult);
    assert(fc_publish_offer(&s, NULL, &pkg, true, true) == FcFailedResult);
    assert(fc_publish_offer(&s, &offer, NULL, true, true) == FcFailedResult);
    FcPackage bad = pkg;
    strcpy(bad.filename, "../outside.fcp.json");
    assert(fc_publish_offer(&s, &offer, &bad, true, true) == FcFailedResult);
    memset(bad.filename, 'x', sizeof bad.filename);
    assert(fc_publish_offer(&s, &offer, &bad, true, true) == FcFailedResult);
    bad = pkg;
    strcpy(bad.id, "another.app");
    snprintf(bad.filename, sizeof bad.filename, "another.app@1.0.0@%s.fcp.json", bad.sha);
    assert(fc_publish_offer(&s, &offer, &bad, true, true) == FcFailedResult);
    bad = pkg;
    strcpy(bad.permissions, "player.sd");
    assert(fc_publish_offer(&s, &offer, &bad, true, true) == FcFailedResult);
    bad = pkg;
    bad.local = false;
    assert(fc_publish_offer(&s, &offer, &bad, true, true) == FcFailedResult);
    bad = pkg;
    bad.sha[64] = 'a';
    assert(fc_publish_offer(&s, &offer, &bad, true, true) == FcFailedResult);
    FcInbox invalid = offer;
    invalid.sha[64] = 'a';
    assert(fc_publish_offer(&s, &invalid, &bad, true, true) == FcFailedResult);
    invalid = offer;
    --invalid.offset;
    assert(fc_publish_offer(&s, &invalid, &pkg, true, true) == FcFailedResult);
    invalid.size = invalid.offset = FC_PACKAGE_MAX + 1;
    assert(fc_publish_offer(&s, &invalid, &pkg, true, true) == FcFailedResult);
    invalid.size = invalid.offset = 0;
    assert(fc_publish_offer(&s, &invalid, &pkg, true, true) == FcFailedResult);
    input.bytes[0] ^= 1;
    assert(fc_publish_offer(&s, &offer, &pkg, true, true) == FcFailedResult);
    input.bytes[0] ^= 1;
    // An attacker can supply a matching digest for malformed JSON.
    const char duplicate[] = "{\"schemaVersion\":\"1.0.0\",";
    memmove(input.bytes + sizeof duplicate - 1, input.bytes + 1, sizeof demo - 2);
    memcpy(input.bytes, duplicate, sizeof duplicate - 1);
    invalid = offer;
    digest(&input, invalid.sha);
    bad = pkg;
    strcpy(bad.sha, invalid.sha);
    snprintf(bad.filename, sizeof bad.filename, "%s@%s@%s.fcp.json", bad.id, bad.version, bad.sha);
    assert(fc_publish_offer(&s, &invalid, &bad, true, true) == FcFailedResult);
    memset(input.bytes, ' ', input.size);
    memcpy(input.bytes, demo, sizeof demo - 1);
    free_heap = offer.size + 1024;
    assert(fc_publish_offer(&s, &offer, &pkg, true, true) == FcFailedResult);
    free_heap = 65536;
    assert(!s.mkdir_calls && !s.stat_calls && !s.creates);

    const char* paths[] = {FC_STAGE,
                           FC_LIBRARY "/../escape.fcp.json",
                           FC_LIBRARY "/a/b.fcp.json",
                           FC_LIBRARY "/a\\b.fcp.json",
                           FC_LIBRARY "/x.json",
                           NULL};
    for(size_t i = 0; i < sizeof paths / sizeof *paths; ++i)
        assert(!fc_store_bytes(&s, offer.bytes, paths[i], offer.size, offer.sha));
    assert(!s.stat_calls && !s.creates);

    for(unsigned i = 1; i <= 3; ++i) {
        s = (Storage){.fail_mkdir = i};
        assert(fc_publish_offer(&s, &offer, &pkg, true, true) == FcFailedResult);
        assert(s.mkdir_calls == i && !s.stat_calls && !s.creates);
    }
    s = (Storage){.phase = FinalRead, .fault = Corrupt};
    assert(fc_publish_offer(&s, &offer, &pkg, true, true) == FcFailedResult);
    assert(!s.final.exists && !s.stage.exists && !s.handles);
    s.fault = None;
    assert(fc_publish_offer(&s, &offer, &pkg, true, true) == FcInstalledResult);
    assert(fc_publish_offer(&s, &offer, &pkg, true, true) == FcFailedResult);
    assert(s.final.exists && s.final.size == input.size && !s.stage.exists && !s.handles);
    assert(!memcmp(s.final.bytes, input.bytes, input.size));
}

void test_store(void) {
    failures(true);
    failures(false);
    offers();
    puts("SD staging, exclusive publication and recovery tests passed");
}
