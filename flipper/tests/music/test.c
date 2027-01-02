#include "../../launcher/music.h"
#include "../../client/json.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// An in-memory FAT-like tree. Entries may deliberately contain names the
// normal filesystem would not return. No host files or real audio are read.
typedef struct {
    const char* parent;
    const char* name;
    uint64_t size;
    bool dir;
    uint8_t bytes[1024];
} Entry;

struct Storage {
    Entry entries[300];
    unsigned count, allocated, files, dirs, opened, visited;
    bool offline, read_error, retry, fail_seek;
};

struct File {
    Storage* storage;
    bool active, dir, open;
    char path[256];
    Entry* entry;
    unsigned position;
    FS_Error error;
};

static Storage sd;
static size_t available = 32768;

size_t memmgr_get_free_heap(void) {
    return available;
}

size_t memmgr_heap_get_max_free_block(void) {
    return available;
}

static void clear(void) {
    assert(!sd.allocated && !sd.dirs && !sd.files);
    memset(&sd, 0, sizeof sd);
}

static Entry* add(const char* parent, const char* name, bool dir) {
    assert(sd.count < 300);
    Entry* entry = &sd.entries[sd.count++];
    *entry = (Entry){.parent = parent, .name = name, .dir = dir};
    if(!dir) {
        // MPEG-2.5, Layer III, 24 kbps, 8 kHz, 216 bytes/frame.
        static const uint8_t header[] = {0xff, 0xe3, 0x38, 0xc0};
        entry->size = 432;
        memcpy(entry->bytes, header, 4);
        memcpy(entry->bytes + 216, header, 4);
    }
    return entry;
}

File* storage_file_alloc(Storage* storage) {
    File* file = calloc(1, sizeof *file);
    assert(file);
    file->storage = storage;
    storage->allocated++;
    return file;
}

void storage_file_free(File* file) {
    assert(!file->active);
    file->storage->allocated--;
    free(file);
}

static bool begin(File* f, const char* path, bool dir) {
    assert(!f->active && strlen(path) < sizeof f->path);
    assert(!strncmp(path, "/ext", 4) && !strstr(path, "../") && !strstr(path, "\\"));
    f->active = true;
    f->dir = dir;
    f->position = 0;
    f->error = FSE_OK;
    strcpy(f->path, path);
    if(f->storage->offline) return false;
    if(dir && !strcmp(path, "/ext")) return f->open = true;
    for(unsigned i = 0; i < sd.count; i++) {
        Entry* e = &sd.entries[i];
        size_t n = strlen(e->parent);
        if(e->dir == dir && !strncmp(path, e->parent, n) && path[n] == '/' &&
           !strcmp(path + n + 1, e->name)) {
            f->entry = e;
            return f->open = true;
        }
    }
    return false;
}

FS_Error storage_common_stat(Storage* storage, const char* path, FileInfo* info) {
    assert(!strcmp(path, "/ext/000-FlipperCast"));
    for(unsigned i = 0; i < storage->count; i++) {
        Entry* e = &storage->entries[i];
        if(!strcmp(e->parent, "/ext") && !strcmp(e->name, "000-FlipperCast")) {
            *info = (FileInfo){.size = e->size, .dir = e->dir};
            return FSE_OK;
        }
    }
    return FSE_NOT_EXIST;
}

bool storage_dir_open(File* f, const char* path) {
    sd.visited++;
    sd.dirs++;
    return begin(f, path, true);
}

bool storage_dir_read(File* f, FileInfo* info, char* name, uint16_t cap) {
    assert(f->active && f->open && f->dir);
    if(sd.read_error) {
        f->error = FSE_NOT_READY;
        return false;
    }
    while(f->position < sd.count) {
        Entry* e = &sd.entries[f->position++];
        if(strcmp(e->parent, f->path)) continue;
        *info = (FileInfo){.size = e->size, .dir = e->dir};
        snprintf(name, cap, "%s", e->name);
        return true;
    }
    f->error = FSE_NOT_EXIST;
    return false;
}

bool storage_dir_close(File* f) {
    assert(f->active && f->dir);
    sd.dirs--;
    f->open = f->active = false;
    return true;
}

bool storage_file_open(File* f, const char* path, FS_AccessMode access, FS_OpenMode mode) {
    assert(access == FSAM_READ && mode == FSOM_OPEN_EXISTING);
    sd.files++;
    sd.opened++;
    return begin(f, path, false);
}

bool storage_file_close(File* f) {
    assert(f->active && !f->dir);
    sd.files--;
    f->open = f->active = false;
    return true;
}

bool storage_file_is_open(File* f) {
    return f->open;
}

FS_Error storage_file_get_error(File* f) {
    return f->error;
}

uint64_t storage_file_size(File* f) {
    assert(f->open && !f->dir);
    return f->entry->size;
}

bool storage_file_seek(File* f, uint32_t offset, bool absolute) {
    assert(absolute && f->open && !f->dir);
    if(offset > f->entry->size || (sd.fail_seek && !offset && f->position)) return false;
    f->position = offset;
    return true;
}

size_t storage_file_read(File* f, void* bytes, size_t count) {
    assert(f->open && !f->dir);
    if(sd.retry || count + f->position > f->entry->size) return 0;
    assert(count + f->position <= sizeof f->entry->bytes);
    memcpy(bytes, f->entry->bytes + f->position, count);
    f->position += count;
    return count;
}

static char frame[512];
static unsigned ids[128];

static void page(FcMusicIndex* index, unsigned number, bool more, unsigned count,
                 const char* const* titles) {
    assert(fc_music_page(index, number, UINT16_MAX, frame, sizeof frame));
    assert(!sd.dirs && !sd.files && strlen(frame) <= 500 && !strchr(frame, '\n'));
    assert(!strstr(frame, "/ext") && !strstr(frame, "000-FlipperCast"));
    char copy[sizeof frame];
    strcpy(copy, frame);
    FcJson json;
    assert(fc_parse(&json, copy, strlen(copy)));
    const FcNode* root = &json.nodes[1];
    int64_t value;
    assert(fc_number(fc_get(&json, root, "v"), &value) && value == 1);
    assert(fc_number(fc_get(&json, root, "seq"), &value) && value == UINT16_MAX);
    assert(fc_number(fc_get(&json, root, "page"), &value) && value == number);
    assert(!strcmp(fc_str(fc_get(&json, root, "type")), "music"));
    assert(!strcmp(fc_str(fc_get(&json, root, "status")), "page"));
    assert(fc_get(&json, root, "more")->kind == (more ? 't' : 'f'));
    const FcNode* items = fc_get(&json, root, "items");
    assert(items->kind == '[');
    unsigned i = 0;
    FC_EACH(&json, item, items) {
        assert(i < count && item->kind == '{' && item->next == item - json.nodes + 5);
        assert(fc_number(fc_get(&json, item, "id"), &value) && value > 0 && value <= UINT16_MAX);
        ids[number * 4 + i] = value;
        const char* title = fc_str(fc_get(&json, item, "title"));
        assert(*title && strlen(title) <= 64 && (!titles || !strcmp(title, titles[i])));
        i++;
    }
    assert(i == count);
}

static void reject(FcMusicIndex* index, unsigned id, File* file) {
    uint32_t size;
    assert(!fc_music_open(index, id, file, &size) && !file->active);
}

static void browsing(void) {
    clear();
    add("/ext", "000-FlipperCast", true);
    add("/ext/000-FlipperCast", "ALBUM", true);
    Entry* one = add("/ext/000-FlipperCast/ALBUM", "Łódź.Mp3", false);
    Entry* tag = add("/ext/000-FlipperCast/ALBUM", "Tagged.mP3", false);
    memmove(tag->bytes + 32, tag->bytes, tag->size);
    memcpy(tag->bytes, "ID3\x04\x00\x00\x00\x00\x00\x16", 10);
    tag->size += 32;
    add("/ext/000-FlipperCast", "Third.MP3", false);
    add("/ext", "السلام\xe2\x80\xae.mp3", false);
    add("/ext", "Fifth.mp3", false);
    add("/ext", "FiFth.MP3", false);
    add("/ext", "Sixth.mp3", false);
    FcMusicIndex* index = fc_music_alloc(&sd);
    File* file = storage_file_alloc(&sd);
    uint32_t size;
    assert(index && !sd.visited);
    assert(!fc_music_page(index, 0, 0, frame, sizeof frame));
    assert(!fc_music_page(index, 0, 65536, frame, sizeof frame));
    assert(!fc_music_page(index, UINT_MAX, 1, frame, sizeof frame));
    assert(!sd.visited);
    assert(!fc_music_page(index, 0, 1, frame, 80) && !frame[0]);
    reject(index, UINT16_MAX - 127, file);
    const char* titles[] = {"Łódź", "Tagged", "Third", "السلام"};
    page(index, 0, true, 4, titles);
    assert(sd.opened == 5 && sd.allocated == 1);
    unsigned first = ids[0];
    reject(index, 0, file);
    reject(index, UINT_MAX, file);
    reject(index, first + 4, file);
    page(index, 1, false, 2, (const char*[]){"Fifth", "Sixth"});
    page(index, 0, true, 4, titles);
    assert(first == ids[0] && sd.opened == 6);
    assert(fc_music_open(index, ids[1], file, &size) && file->entry == tag &&
           file->position == 0 && size == tag->size);
    assert(!fc_music_open(index, first, file, &size) && file->entry == tag);
    storage_file_close(file);
    one->size++;
    reject(index, first, file);
    one->size--;
    one->bytes[55]++;
    reject(index, first, file);
    one->bytes[55]--;
    sd.retry = true;
    reject(index, first, file);
    sd.retry = false;
    sd.fail_seek = true;
    reject(index, first, file);
    sd.fail_seek = false;
    one->name = "replaced.mp3";
    reject(index, first, file);
    fc_music_free(index);
    index = fc_music_alloc(&sd);
    page(index, 0, true, 4, NULL);
    reject(index, first, file);
    fc_music_free(index);
    storage_file_free(file);
}

static void filtering(void) {
    clear();
    const char* blocked[] = {"Apps_Data", "Settings", "PRIVATE", ".hidden", "../int",
                             "System Volume Information", "nFc", "APPS_D~1", "config",
                             "U2F", "badusb", "apps", "update", "..", ".", "keys"};
    for(unsigned i = 0; i < sizeof blocked / sizeof *blocked; i++)
        add("/ext", blocked[i], true);
    const char* bad[] = {"..", ".mp3", ".hidden.MP3", "nested/file.mp3", "a\\b.mp3",
                         "x.mp3.", "y.mp3 ", "z.mp3.txt", "a:b.mp3", "a\"b.mp3",
                         "q\n.mp3", "\xff.mp3", "\xc0\xaf.mp3", "\xed\xa0\x80.mp3",
                         "\xf4\x90\x80\x80.mp3", "\xe0\x80\x80.mp3", "\xf0\x80\x80\x80.mp3"};
    for(unsigned i = 0; i < sizeof bad / sizeof *bad; i++)
        add("/ext", bad[i], false);
    add("/ext", "large.mp3", false)->size = 256UL * 1024 * 1024 + 1;
    add("/ext", "empty.mp3", false)->size = 0;
    add("/ext", "overflow.mp3", false)->size = UINT64_MAX;
    add("/ext", "pretend.mp3", false)->bytes[0] = 0;
    add("/ext", "badframe.mp3", false)->bytes[216] = 0;
    add("/ext", "truncated.mp3", false)->size--;
    memcpy(add("/ext", "badtag.mp3", false)->bytes, "ID3\x03\0\0\x80\0\0\0", 10);
    add("/ext", "\xe2\x80\x8e.mp3", false);
    char long_name[300];
    memset(long_name, 'a', 63);
    strcpy(long_name + 63, "🌐.mp3");
    add("/ext", long_name, false);
    char oversized[400];
    memset(oversized, 'x', 390);
    strcpy(oversized + 390, ".mp3");
    add("/ext", oversized, false);
    FcMusicIndex* index = fc_music_alloc(&sd);
    char title[64];
    memset(title, 'a', 63);
    title[63] = 0;
    page(index, 0, false, 2, (const char*[]){"Track", title});
    assert(sd.visited == 1 && sd.opened == 6);
    fc_music_free(index);
}

static void versions(void) {
    clear();
    Entry* mpeg1 = add("/ext", "MPEG1.mp3", false);
    mpeg1->size = 835;
    // 128 kbps, 44.1 kHz, second frame padded.
    memcpy(mpeg1->bytes, "\xff\xfb\x90\x00", 4);
    memcpy(mpeg1->bytes + 417, "\xff\xfb\x92\x00", 4);
    Entry* mpeg2 = add("/ext", "MPEG2.mp3", false);
    mpeg2->size = 144;
    // 16 kbps, 16 kHz.
    memcpy(mpeg2->bytes, "\xff\xf3\x28\x00", 4);
    memcpy(mpeg2->bytes + 72, "\xff\xf3\x28\x00", 4);
    FcMusicIndex* index = fc_music_alloc(&sd);
    page(index, 0, false, 2, (const char*[]){"MPEG1", "MPEG2"});
    fc_music_free(index);
}

static void limits(void) {
    clear();
    available = 2048;
    assert(!fc_music_alloc(&sd));
    available = 32768;
    FcMusicIndex* index = fc_music_alloc(&sd);
    sd.offline = true;
    assert(!fc_music_page(index, 0, 1, frame, sizeof frame));
    sd.offline = false;
    sd.read_error = true;
    assert(!fc_music_page(index, 0, 1, frame, sizeof frame));
    sd.read_error = false;
    page(index, 0, false, 0, NULL);
    fc_music_free(index);
    clear();
    char paths[8][64] = {"/ext"};
    for(unsigned i = 0; i < 7; i++) {
        add(paths[i], "dir", true);
        strcpy(paths[i + 1], paths[i]);
        strcat(paths[i + 1], "/dir");
    }
    add(paths[7], "Too Deep.mp3", false);
    add(paths[6], "Deep.mp3", false);
    add("/ext", "Root.mp3", false);
    index = fc_music_alloc(&sd);
    page(index, 0, false, 2, (const char*[]){"Deep", "Root"});
    fc_music_free(index);
    clear();
    char names[160][80];
    for(unsigned i = 0; i < 160; i++) {
        snprintf(names[i], sizeof names[i], "%03u.mp3", i);
        add("/ext", names[i], false);
    }
    add("/ext", "000-FlipperCast", true);
    add("/ext/000-FlipperCast", "First.mp3", false);
    index = fc_music_alloc(&sd);
    page(index, 0, true, 4, (const char*[]){"First", "000", "001", "002"});
    for(unsigned i = 0; i < 32; i++)
        page(index, i, i != 31, 4, NULL);
    assert(sd.opened == 128);
    fc_music_free(index);
    clear();
    for(unsigned i = 0; i < 100; i++) {
        snprintf(names[i], sizeof names[i], "%064u.mp3", i);
        add("/ext", names[i], false);
    }
    index = fc_music_alloc(&sd);
    page(index, 0, true, 4, NULL);
    size_t cap = strlen(frame) + 1;
    assert(!fc_music_page(index, 0, UINT16_MAX, frame, cap - 1) && !frame[0]);
    assert(fc_music_page(index, 0, UINT16_MAX, frame, cap));
    page(index, 12, false, 3, NULL);
    assert(sd.opened == 51);
    fc_music_free(index);
    clear();
}

int main(void) {
    browsing();
    filtering();
    versions();
    limits();
    puts("music scanner tests passed");
    return 0;
}
