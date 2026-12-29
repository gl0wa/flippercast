#pragma once
#include "../client/json.h"
#include "../vendor/sha256.h"

#define FC_PACKAGE_MAX 16384
#define FC_FILE_NAME 160
typedef struct {
    char id[65];
    char version[18];
    char source[201];
    char name[65];
    char permissions[32];
    char sha[65];
    char filename[FC_FILE_NAME];
    bool local;
    bool hybrid;
} FcPackage;

void fc_hash_finish(SHA256_CTX* ctx, char hex[65]);
bool fc_package(const FcJson* doc, FcPackage* pkg);
bool fc_release(const FcJson* doc, const FcJson* package, const char* hash, size_t size);
const char* fc_release_path(const FcJson* doc);
