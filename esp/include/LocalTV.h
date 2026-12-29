#pragma once
#include <Arduino.h>

class LocalTV {
  String host, ticket, token;
  uint32_t started = 0, last = 0;
  int post(const char *path, const char *body, String *reply = nullptr);

 public:
  void begin(const char *ip) { host = ip; }
  bool playing() const { return token.length() == 32 && millis() - started < 3600000; }
  bool pending() const { return ticket.length() != 0; }
  String pair(const char *code);
  bool poll(void (*onMessage)(const uint8_t *, size_t));
  bool send(const char *body, String *reply = nullptr);
  bool stop();
};
