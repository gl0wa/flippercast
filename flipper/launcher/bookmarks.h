#pragma once

#include "../client/flippercast.h"
#include <storage/storage.h>

// The TV verifies bundled packages. These opaque digests convey no permissions.
bool fc_bookmarks(Storage* storage, const FcJson* request, char reply[FC_FRAME]);
