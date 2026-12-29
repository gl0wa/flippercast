#pragma once
#include "inbox.h"
#include <storage/storage.h>

#define FC_ROOT "/ext/apps_data/flippercast"
#define FC_LIBRARY FC_ROOT "/installed"
#define FC_STAGE FC_ROOT "/install.tmp"

// Copy exactly the reviewed bytes. Only synced, read-back verified files
// become visible in the library. Caller retains ownership of source.
bool fc_store(Storage* storage, File* source, const char* dest, size_t size, const char* expected);
bool fc_store_bytes(Storage* storage, const uint8_t* bytes, const char* dest, size_t size,
                    const char* expected);

bool fc_library(Storage* storage);
FcSdResult fc_publish_offer(Storage* storage, const FcInbox* inbox, const FcPackage* pkg,
                            bool approved, bool current);
