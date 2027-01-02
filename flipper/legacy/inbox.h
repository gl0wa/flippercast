#pragma once
// Retired UART compatibility helpers. Excluded from both Flipper apps.
#include "../launcher/store.h"

// A received offer is only a descriptor. The caller supplies RAM after consent.
// No path, package content or allocation is accepted from an offer.
typedef struct {
    char sha[65];
    uint32_t size;
    uint32_t offset;
    uint32_t offered;
    uint32_t requested;
    uint8_t* bytes;
} FcInbox;

bool fc_offer(FcInbox* inbox, const FcJson* doc, uint32_t now);
bool fc_download(FcInbox* inbox, FcClient* client, uint8_t* buffer, size_t capacity, uint32_t now);
bool fc_data(FcInbox* inbox, FcClient* client, const FcJson* doc, uint32_t now);
bool fc_verify_offer(const FcInbox* inbox, FcPackage* pkg, char* scratch, size_t capacity);
FcSdResult fc_publish_offer(Storage* storage, const FcInbox* inbox, const FcPackage* pkg,
                            bool approved, bool current);
