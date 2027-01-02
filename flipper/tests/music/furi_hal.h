#pragma once
#include <stdint.h>

static inline uint32_t furi_hal_random_get(void) {
    return UINT16_MAX - 128;
}
