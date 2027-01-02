#include "music.h"
#include "../vendor/sha256.h"
#include <core/memmgr_heap.h>
#include <furi_hal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PREFERRED_FOLDER "000-FlipperCast"
#define PREFERRED_PATH "/ext/" PREFERRED_FOLDER

enum {
    PageSize = 4,
    MaxTracks = 128,
    MaxDepth = 6,
    MaxPath = 256,
    MaxTitle = 64,
    MaxEntries = 4096,
    MaxDirs = 256,
    MaxCandidates = 256,
    SampleBytes = 8,
};

typedef struct {
    uint16_t dir, name;
    uint32_t size;
    uint8_t sample[SampleBytes];
} Track;

// Resume by directory position only for discovery. A play request always uses
// the exact saved path and never resolves an ID by position on a changed SD.
typedef struct {
    uint16_t length, consumed;
} Cursor;

struct FcMusicIndex {
    Storage* storage;
    Track tracks[MaxTracks];
    char names[3584]; // Store each run's common directory only once.
    char path[MaxPath];
    Cursor stack[MaxDepth + 1];
    uint16_t first, count, used, entries, dirs, candidates;
    uint8_t depth;
    bool listed[MaxTracks / PageSize], preferred, done;
};

_Static_assert(sizeof(FcMusicIndex) <= 6144, "music index RAM budget");

FcMusicIndex* fc_music_alloc(Storage* storage) {
    if(!storage || memmgr_heap_get_max_free_block() < sizeof(FcMusicIndex) + 512 ||
       memmgr_get_free_heap() < sizeof(FcMusicIndex) + 6000)
        return NULL;
    FcMusicIndex* index = malloc(sizeof *index);
    if(!index) return NULL;
    memset(index, 0, sizeof *index);
    index->storage = storage;
    strcpy(index->path, "/ext");
    index->stack[0].length = 4;
    // FAT enumeration follows insertion order. Reserve the first visit for
    // the dedicated music folder even on a card with a large existing library.
    FileInfo info;
    if(storage_common_stat(storage, PREFERRED_PATH, &info) == FSE_OK && file_info_is_dir(&info)) {
        strcpy(index->path, PREFERRED_PATH);
        index->depth = 1;
        index->stack[1].length = sizeof PREFERRED_PATH - 1;
        index->preferred = true;
        index->dirs++;
    }
    // The launcher owns one session at a time. Issue disjoint ranges on
    // reconnect, with a fresh starting point when the FAP itself restarts.
    static unsigned next;
    if(!next) next = 1 + furi_hal_random_get() % (UINT16_MAX - MaxTracks + 1);
    index->first = next;
    next += MaxTracks;
    if(next > UINT16_MAX - MaxTracks + 1) next = 1;
    return index;
}

void fc_music_free(FcMusicIndex* index) {
    free(index);
}

static bool equal_fold(const char* name, const char* other) {
    while(*name && *other) {
        char c = *name++;
        if(c >= 'A' && c <= 'Z') c += 'a' - 'A';
        char expected = *other++;
        if(expected >= 'A' && expected <= 'Z') expected += 'a' - 'A';
        if(c != expected) return false;
    }
    return !*name && !*other;
}

static bool public_folder(const char* name) {
    static const char* const excluded[] = {
        "apps", "apps_data", "apps_assets", "apps_manifests", "assets", "asset_packs",
        "badusb", "badkb", "bad_kb", "dolphin", "ibutton", "infrared", "lfrfid", "nfc",
        "subghz", "subghz_remote", "u2f", "update", "updates", "firmware", "backups",
        "settings", "config", "system", "private", "secrets", "keys", "authenticator",
        "system volume information", "$recycle.bin", "unirf", "momentum", "wifi",
    };
    for(size_t i = 0; i < sizeof excluded / sizeof *excluded; i++)
        if(equal_fold(name, excluded[i])) return false;
    return true;
}

// Check every component, including directories. Reject FAT normalization,
// separators, alternate volumes and ambiguous short-name aliases. Validate
// literal UTF-8 before copying whole code points into the JSON title.
static bool component(const char* name, size_t length, char* title) {
    if(!length || name[0] == '.' || name[0] == ' ' || name[length - 1] == '.' ||
       name[length - 1] == ' ')
        return false;
    size_t used = 0;
    bool full = false;
    for(size_t i = 0; i < length;) {
        size_t start = i;
        uint32_t c = (uint8_t)name[i++];
        if(c < 0x80) {
            if(c < 32 || c == 127 || strchr("/\\:\"<>|?*", c) ||
               (c == '~' && i < length && name[i] >= '0' && name[i] <= '9'))
                return false;
        } else {
            if(c < 0xc2 || c > 0xf4) return false;
            unsigned n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            c &= 0x7f >> (n + 1);
            for(unsigned j = 0; j < n; j++) {
                if(i == length || (name[i] & 0xc0) != 0x80) return false;
                c = (c << 6) | (name[i++] & 63);
            }
            if((n == 2 && c < 0x800) || (n == 3 && c < 0x10000) || c > 0x10ffff ||
               (c >= 0xd800 && c <= 0xdfff))
                return false;
        }
        if(!title || full || start + 4 >= length) continue;
        if(c <= 0x9f && c >= 0x80) continue;
        if(c == 0x61c || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) ||
           (c >= 0x2060 && c <= 0x206f) || c == 0xfeff)
            continue;
        if(used + i - start > MaxTitle) {
            full = true;
            continue;
        }
        memcpy(title + used, name + start, i - start);
        used += i - start;
    }
    if(title) {
        while(used && title[used - 1] == ' ')
            used--;
        title[used] = 0;
        if(!used) strcpy(title, "Track");
    }
    return true;
}

// MPEG-1, 2 and 2.5 Layer III. Require another frame at the computed
// boundary so a renamed document or a tag alone cannot be streamed.
static unsigned frame_size(const uint8_t* b) {
    static const uint16_t rates[][14] = {
        {8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
        {32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
    };
    static const unsigned hz[] = {44100, 48000, 32000};
    unsigned version = (b[1] >> 3) & 3, rate = b[2] >> 4, freq = (b[2] >> 2) & 3;
    if(b[0] != 255 || (b[1] & 0xe6) != 0xe2 || version == 1 || !rate || rate == 15 ||
       freq == 3)
        return 0;
    unsigned sample = hz[freq] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    return (version == 3 ? 144000 : 72000) * rates[version == 3][rate - 1] / sample +
           ((b[2] >> 1) & 1);
}

static bool read_at(File* file, uint32_t offset, uint8_t* bytes, size_t n) {
    return storage_file_seek(file, offset, true) && storage_file_read(file, bytes, n) == n &&
           storage_file_get_error(file) == FSE_OK;
}

// A bounded change detector, not a digest of a potentially 256 MiB track.
static bool probe(File* file, uint32_t size, uint8_t* sample) {
    uint8_t head[10], audio[128], digest[32];
    if(storage_file_size(file) != size || size < sizeof head ||
       !read_at(file, 0, head, sizeof head))
        return false;
    uint32_t offset = 0;
    if(!memcmp(head, "ID3", 3)) {
        if(head[3] < 2 || head[3] > 4) return false;
        for(unsigned i = 6; i < 10; i++) {
            if(head[i] & 128) return false;
            offset = offset * 128 + head[i];
        }
        offset += head[3] == 4 && (head[5] & 16) ? 20 : 10;
    }
    if(offset > size || size - offset < 4) return false;
    size_t n = size - offset;
    if(n > sizeof audio) n = sizeof audio;
    if(!read_at(file, offset, audio, n)) return false;
    unsigned stride = frame_size(audio);
    if(!stride || stride + 4 > size - offset) return false;
    uint8_t next[128];
    size_t m = size - offset - stride;
    if(m > sizeof next) m = sizeof next;
    if(!read_at(file, offset + stride, next, m) ||
       (audio[1] & 0xfe) != (next[1] & 0xfe) || (audio[2] & 12) != (next[2] & 12))
        return false;
    unsigned second = frame_size(next);
    if(!second || stride + second > size - offset) return false;
    SHA256_CTX ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, head, sizeof head);
    sha256_update(&ctx, audio, n);
    sha256_update(&ctx, next, m);
    sha256_final(&ctx, digest);
    memcpy(sample, digest, SampleBytes);
    return true;
}

static void remember(FcMusicIndex* index, File* file, const char* name, size_t length,
                     uint32_t size) {
    Track* track = &index->tracks[index->count];
    char* path = index->path;
    size_t dir = index->stack[index->depth].length;
    // A changed directory can repeat an entry when we resume. Avoid opening
    // an already listed file, which may currently be playing on another handle.
    for(unsigned i = 0; i < index->count; i++) {
        const Track* existing = &index->tracks[i];
        if(equal_fold(name, index->names + existing->name) &&
           equal_fold(path, index->names + existing->dir))
            return;
    }
    bool shared = index->count && !strcmp(path, index->names + track[-1].dir);
    size_t need = (shared ? 0 : dir + 1) + length + 1;
    if(index->used + need > sizeof index->names) {
        index->done = true;
        return;
    }
    path[dir] = '/';
    memcpy(path + dir + 1, name, length + 1);
    bool valid = storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING) &&
                 probe(file, size, track->sample);
    path[dir] = 0;
    if(!storage_file_close(file) || !valid) return;
    track->size = size;
    if(shared) {
        track->dir = track[-1].dir;
    } else {
        track->dir = index->used;
        memcpy(index->names + index->used, path, dir + 1);
        index->used += dir + 1;
    }
    track->name = index->used;
    memcpy(index->names + index->used, name, length + 1);
    index->used += length + 1;
    index->count++;
}

// Stop after one lookahead track. Cursor state is small and no directory
// remains open between requests, including when the manual browser is used.
static bool discover(FcMusicIndex* index, unsigned wanted) {
    if(index->done || index->count >= wanted) return true;
    if(memmgr_get_free_heap() < 6000) return false;
    File* dirs[MaxDepth + 1] = {0};
    File* file = storage_file_alloc(index->storage);
    if(!file) return false;
    bool ok = true;
    char name[MaxPath];
    FileInfo info;
    while(!index->done && index->count < wanted) {
        if(index->count == MaxTracks || index->entries == MaxEntries ||
           index->candidates == MaxCandidates) {
            index->done = true;
            break;
        }
        Cursor* cursor = &index->stack[index->depth];
        File** dir = &dirs[index->depth];
        bool end = false, skipped = false;
        if(!*dir) {
            *dir = storage_file_alloc(index->storage);
            if(!*dir) {
                ok = false;
                break;
            }
            if(!storage_dir_open(*dir, index->path)) {
                if(!index->depth) {
                    ok = false;
                    break;
                }
                end = skipped = true;
            }
            for(unsigned i = 0; !end && i < cursor->consumed; i++)
                end = !storage_dir_read(*dir, &info, name, sizeof name - 1);
        }
        if(end || !storage_dir_read(*dir, &info, name, sizeof name - 1)) {
            FS_Error error = storage_file_get_error(*dir);
            storage_dir_close(*dir);
            storage_file_free(*dir);
            *dir = NULL;
            if(!skipped && error != FSE_OK && error != FSE_NOT_EXIST) {
                ok = false;
                break;
            }
            if(!index->depth) {
                index->done = true;
                break;
            }
            index->path[index->stack[--index->depth].length] = 0;
            continue;
        }
        cursor->consumed++;
        index->entries++;
        name[sizeof name - 1] = 0;
        size_t length = strlen(name);
        size_t total = cursor->length + 1 + length;
        if(total >= MaxPath || !component(name, length, NULL)) continue;
        if(file_info_is_dir(&info)) {
            if(!index->depth && index->preferred && equal_fold(name, PREFERRED_FOLDER)) continue;
            if(index->depth == MaxDepth || index->dirs == MaxDirs || !public_folder(name))
                continue;
            index->dirs++;
            index->path[cursor->length] = '/';
            memcpy(index->path + cursor->length + 1, name, length + 1);
            index->stack[++index->depth] = (Cursor){.length = total};
        } else if(length > 4 && equal_fold(name + length - 4, ".mp3") && info.size &&
                  info.size <= 256UL * 1024 * 1024) {
            index->candidates++;
            remember(index, file, name, length, info.size);
        }
    }
    for(unsigned i = 0; i <= MaxDepth; i++) {
        if(!dirs[i]) continue;
        storage_dir_close(dirs[i]);
        storage_file_free(dirs[i]);
    }
    storage_file_free(file);
    return ok;
}

bool fc_music_page(FcMusicIndex* index, unsigned page, unsigned seq, char* out, size_t cap) {
    if(!out || !cap) return false;
    out[0] = 0;
    if(!index || !seq || seq > UINT16_MAX || page >= MaxTracks / PageSize) return false;
    unsigned start = page * PageSize, end = start + PageSize;
    if(!discover(index, end + 1)) return false;
    if(cap > 501) cap = 501;
    int n = snprintf(out, cap,
                     "{\"v\":1,\"type\":\"music\",\"seq\":%u,\"status\":\"page\","
                     "\"page\":%u,\"more\":%s,\"items\":[",
                     seq, page, index->count > end ? "true" : "false");
    if(n < 0 || (size_t)n >= cap) goto fail;
    size_t used = n;
    for(unsigned i = start; i < end && i < index->count; i++) {
        char title[MaxTitle + 1];
        const char* name = index->names + index->tracks[i].name;
        if(!component(name, strlen(name), title)) goto fail;
        n = snprintf(out + used, cap - used, "%s{\"id\":%u,\"title\":\"%s\"}",
                     i == start ? "" : ",", index->first + i, title);
        if(n < 0 || (size_t)n >= cap - used) goto fail;
        used += n;
    }
    if(used + 3 > cap) goto fail;
    memcpy(out + used, "]}", 3);
    index->listed[page] = true;
    return true;
fail:
    out[0] = 0;
    return false;
}

bool fc_music_open(FcMusicIndex* index, unsigned id, File* file, uint32_t* size) {
    if(!index || !file || !size || id < index->first || id - index->first >= index->count ||
       !index->listed[(id - index->first) / PageSize] || storage_file_is_open(file))
        return false;
    const Track* track = &index->tracks[id - index->first];
    char path[MaxPath];
    uint8_t sample[sizeof track->sample];
    int n = snprintf(path, sizeof path, "%s/%s", index->names + track->dir,
                     index->names + track->name);
    if(n < 0 || (size_t)n >= sizeof path) return false;
    if(!storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING) ||
       !probe(file, track->size, sample) || memcmp(sample, track->sample, sizeof sample) ||
       !storage_file_seek(file, 0, true)) {
        storage_file_close(file);
        return false;
    }
    *size = track->size;
    return true;
}
