#pragma once
#include <WiFi.h>
#include <cerrno>

constexpr int MSG_DONTWAIT = 1;
inline int send(int, const uint8_t *bytes, size_t size, int flags) {
  Socket &s = socketStub();
  assert(s.connected && flags == MSG_DONTWAIT && size <= 1460);
  if (!s.writable) {
    errno = EAGAIN;
    return -1;
  }
  size_t written = std::min(s.writable, size);
  s.output.append((const char *)bytes, written);
  return int(written);
}
