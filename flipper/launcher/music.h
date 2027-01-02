#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <storage/storage.h>

typedef struct FcMusicIndex FcMusicIndex;

// Create only after sharing is approved. Discard on disconnect.
FcMusicIndex* fc_music_alloc(Storage* storage);
void fc_music_free(FcMusicIndex* index);

// Writes a complete JSON frame without a newline. Pages start at zero.
bool fc_music_page(FcMusicIndex* index, unsigned page, unsigned seq, char* out, size_t cap);

// Pass a closed file. On success the caller owns the open file at offset zero.
bool fc_music_open(FcMusicIndex* index, unsigned id, File* file, uint32_t* size);
