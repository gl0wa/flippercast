#pragma once
#include "WiFi.h"

#define SET_LOOP_TASK_STACK_SIZE(x)
constexpr int SERIAL_8N1 = 0, FC_RX = 44, FC_TX = 43, WIFI_STA = 0;
inline void delay(unsigned) {}
inline unsigned uxTaskGetStackHighWaterMark(void *) { return 5120; }
inline uint32_t esp_random() {
  static unsigned index = 0;
  const uint32_t sample[] = {0, 0xffffffff, 0x7fffffff, 42, 43};
  return sample[index++ % 5];
}
struct HardwareSerial {
  std::string log;
  void begin(int, int = 0, int = 0, int = 0) {}
  void setRxBufferSize(size_t) {}
  void flush() {}
  explicit operator bool() const { return true; }
  int available() { return 0; }
  int read() { return -1; }
  void print(const char *s) { log += s; }
  void print(char c) { log += c; }
  void println(const char *s) { log += s; log += '\n'; }
};
extern HardwareSerial Serial, Serial1;
struct Platform {
  void restart() {}
  unsigned getFreeHeap() { return 40000; }
  unsigned getMinFreeHeap() { return 32000; }
  unsigned getMaxAllocHeap() { return 24000; }
  unsigned getPsramSize() { return 2000000; }
};
extern Platform ESP;
