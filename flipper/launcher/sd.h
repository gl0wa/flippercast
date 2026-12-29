#pragma once
#include "inbox.h"
#include <storage/storage.h>
#include <dialogs/dialogs.h>

typedef enum { FcInstall, FcInstalled, FcMusic } FcBrowse;
typedef struct {
    Storage* storage;
    DialogsApp* dialogs;
    File* file;
    FcPackage package;
    uint32_t size;
    bool music;
    const char* mode;
} FcSD;

// On success, leaves a user-approved file open and positioned for streaming.
bool fc_browse(FcSD* sd, FcBrowse action);
bool fc_confirm(DialogsApp* dialogs, const char* title, const char* text, const char* action);
FcSdResult fc_install_offer(FcSD* sd, const FcInbox* inbox);
