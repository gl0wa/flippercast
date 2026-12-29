#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t data[1024];
    size_t size, offset;
    bool opened;
} File;
typedef struct {
    File stage;
    bool published;
} Storage;
enum { FSAM_READ_WRITE, FSOM_CREATE_ALWAYS, FSE_OK };
bool storage_common_exists(Storage*, const char*);
File* storage_file_alloc(Storage*);
bool storage_file_open(File*, const char*, int, int);
bool storage_file_copy_to_file(File*, File*, size_t);
bool storage_file_sync(File*);
size_t storage_file_size(File*);
bool storage_file_seek(File*, size_t, bool);
size_t storage_file_read(File*, void*, size_t);
bool storage_file_close(File*);
void storage_file_free(File*);
int storage_common_rename(Storage*, const char*, const char*);
int storage_common_remove(Storage*, const char*);
size_t storage_file_write(File*, const void*, size_t);
bool storage_simply_mkdir(Storage*, const char*);
