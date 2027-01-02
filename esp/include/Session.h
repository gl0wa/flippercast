#pragma once
#include <Arduino.h>

namespace fc {
// Only this non-secret, short-lived number crosses UART. Keep the receiver's
// real session and transport IDs private, even if they change between polls.
class Session {
  uint32_t token = 0, previous = 0;
  String session, transport;

 public:
  uint32_t observe(bool active, const String &appSession, const String &channelId) {
    if (!active) {
      token = 0;
      return 0;
    }
    if (token && session == appSession && transport == channelId) return token;
    session = appSession;
    transport = channelId;
    do token = esp_random() & 0x7fffffffu; while (!token || token == previous);
    previous = token;
    return token;
  }
};
}  // namespace fc
