#pragma once
struct wifi_scan_config_t {
  bool show_hidden;
  int scan_type, home_chan_dwell_time;
  struct { int passive; } scan_time;
};
using esp_err_t = int;
constexpr int ESP_OK = 0, ESP_ERR_WIFI_STATE = 1, WIFI_SCAN_TYPE_PASSIVE = 2;
inline int esp_wifi_scan_start(wifi_scan_config_t *, bool) { return ESP_OK; }
inline void esp_wifi_scan_stop() {}
