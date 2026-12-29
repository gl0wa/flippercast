// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t reports;
    uint32_t hid;
    bool complete;
    uint8_t status;
} FcScan;

// HCI LE Advertising Report payload after the subevent byte. Count reports,
// never retain peer identifiers. A listed HID service is only a hint.
static inline bool fc_has_hid(const uint8_t* data, size_t size) {
    while(size) {
        size_t length = *data++;
        size--;
        if(!length || length > size) break;
        // Incomplete or complete list of little-endian 16-bit service UUIDs.
        if((data[0] == 0x02 || data[0] == 0x03) && (length % 2 == 1)) {
            for(size_t i = 1; i < length; i += 2) {
                if(data[i] == 0x12 && data[i + 1] == 0x18) return true;
            }
        }
        data += length;
        size -= length;
    }
    return false;
}

static inline void fc_reports(FcScan* scan, const uint8_t* data, size_t size) {
    if(!size) return;
    uint8_t count = *data++;
    size--;
    for(size_t i = 0; i < count; i++) {
        // Event type, address type, address[6], length, data[length], RSSI.
        if(size < 10 || data[8] > 31) return;
        size_t stride = 10 + data[8];
        if(stride > size) return;
        scan->reports++;
        if(fc_has_hid(data + 9, data[8])) scan->hid++;
        data += stride;
        size -= stride;
    }
}

// Serialized with the existing GAP event handler by its state mutex.
FcScan fc_scan_snapshot(bool reset);
