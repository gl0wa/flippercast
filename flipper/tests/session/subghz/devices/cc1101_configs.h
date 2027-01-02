#pragma once
#define furi_hal_region_is_frequency_allowed(frequency) ((frequency) == 0)
#define furi_hal_subghz_is_frequency_valid(frequency) false
#define furi_hal_subghz_reset() ((void)0)
#define furi_hal_subghz_load_custom_preset(preset) ((void)0)
#define furi_hal_subghz_set_frequency_and_path(frequency) ((void)0)
#define furi_hal_subghz_rx() ((void)0)
#define furi_hal_subghz_get_rssi() 0
#define furi_hal_subghz_idle() ((void)0)
#define furi_hal_subghz_sleep() ((void)0)
