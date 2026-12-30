#pragma once
#include <WiFi.h>
#include "Media.h"

class MediaServer {
  WiFiServer server{8788, 1};
  WiFiClient client;
  IPAddress tv;
  String path, header;
  uint32_t touched = 0, opened = 0;
  bool streaming = false, seekable = false;
  void respond();
  void reject(const char *reason);

 public:
  fc::Ring ring;
  String start(size_t length, IPAddress peer, bool pull = false);
  bool active() const { return streaming; }
  void poll();
  void close();
};
