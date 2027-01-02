#pragma once
#include "../../storage/storage.h"

struct FileInfo {
    uint64_t size;
    bool dir;
};

static inline bool file_info_is_dir(const FileInfo* info) {
    return info->dir;
}

bool storage_file_is_open(File*);
bool storage_dir_open(File*, const char*);
bool storage_dir_read(File*, FileInfo*, char*, uint16_t);
bool storage_dir_close(File*);
