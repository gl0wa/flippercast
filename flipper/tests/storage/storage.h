#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { FSE_OK, FSE_NOT_READY, FSE_NOT_EXIST } FS_Error;
typedef enum { FSAM_READ, FSAM_WRITE } FS_AccessMode;
typedef enum { FSOM_OPEN_EXISTING, FSOM_CREATE_NEW, FSOM_CREATE_ALWAYS } FS_OpenMode;
typedef struct FileInfo FileInfo;
typedef struct File File;
typedef struct Storage Storage;
FS_Error storage_common_stat(Storage*, const char*, FileInfo*);
File* storage_file_alloc(Storage*);
bool storage_file_open(File*, const char*, FS_AccessMode, FS_OpenMode);
FS_Error storage_file_get_error(File*);
bool storage_file_sync(File*);
uint64_t storage_file_size(File*);
bool storage_file_seek(File*, uint32_t, bool);
size_t storage_file_read(File*, void*, size_t);
bool storage_file_close(File*);
void storage_file_free(File*);
FS_Error storage_common_remove(Storage*, const char*);
size_t storage_file_write(File*, const void*, size_t);
bool storage_simply_mkdir(Storage*, const char*);
