// SPDX-License-Identifier: GPL-3.0-or-later
#include "fc_scan.h"
#include <assert.h>

int main(void) {
    const uint8_t reports[] = {
        2, 0, 0, 0, 0, 0, 0, 0, 0, 9, 2, 1, 6, 5, 3, 0x0f, 0x18, 0x12, 0x18, 0,
        4, 1, 0, 0, 0, 0, 0, 0, 4, 3, 9, 0x12, 0x18, 0,
    };
    for(size_t n = 0; n <= sizeof(reports); n++) {
        FcScan scan = {0};
        fc_reports(&scan, reports, n);
        assert(scan.reports == (unsigned)(n >= 20) + (unsigned)(n == sizeof(reports)));
        assert(scan.hid == (unsigned)(n >= 20));
    }
    uint8_t field[] = {3, 2, 0x12, 0x18, 0};
    for(unsigned n = 0; n < 256; n++) {
        field[0] = n;
        assert(fc_has_hid(field, sizeof(field)) == (n == 3));
    }
    uint8_t oversized[43] = {1, [9] = 32};
    FcScan scan = {0};
    fc_reports(&scan, oversized, sizeof(oversized));
    assert(!scan.reports);
}
