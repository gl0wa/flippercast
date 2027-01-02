#pragma once
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

struct String : std::string {
  using std::string::string;
  String(std::string s) : std::string(s) {}
  bool isEmpty() const { return empty(); }
  bool reserve(size_t n) { std::string::reserve(n); return true; }
  bool concat(char c) { push_back(c); return true; }
  bool endsWith(const char *s) const {
    return size() >= strlen(s) && compare(size() - strlen(s), strlen(s), s) == 0;
  }
};

struct IPAddress {
  int id;
  bool operator!=(IPAddress other) const { return id != other.id; }
  String toString() const { return "192.168.10.2"; }
};
struct Radio {
  IPAddress localIP() { return {1}; }
  bool isConnected() const { return true; }
  void scanDelete() {}
  int scanComplete() { return 0; }
  int channel(int) { return 0; }
  int RSSI(int) { return 0; }
  void persistent(bool) {}
  void mode(int) {}
  void setSleep(bool) {}
  void setAutoReconnect(bool) {}
  void begin(const char *, const char *) {}
};
extern Radio WiFi;

struct Socket {
  bool listening = false, queued = false, connected = false;
  size_t cursor = 0, writable = 1460, headerLimit = 512;
  IPAddress peer{};
  std::string input, output;

  void connect(std::string request, IPAddress address = {2}) {
    assert(listening && !connected && !queued);
    queued = true;
    peer = address;
    cursor = 0;
    input = request;
    output.clear();
  }
};
inline Socket &socketStub() {
  static Socket socket;
  return socket;
}

struct WiFiClient {
  bool connected() { return socketStub().connected; }
  explicit operator bool() { return connected(); }
  int fd() { return 1; }
  void stop() { socketStub().connected = false; }
  IPAddress remoteIP() { return socketStub().peer; }
  size_t available() { return socketStub().input.size() - socketStub().cursor; }
  char read() { return socketStub().input.at(socketStub().cursor++); }
  size_t print(const char *s) {
    size_t count = std::min(strlen(s), socketStub().headerLimit);
    socketStub().output.append(s, count);
    return count;
  }
  template <class... Args> void printf(const char *format, Args... args) {
    char text[512];
    int n = snprintf(text, sizeof text, format, args...);
    assert(n > 0 && n < int(sizeof text));
    print(text);
  }
};
struct WiFiServer {
  WiFiServer(unsigned port, unsigned clients) { assert(port == 8788 && clients == 1); }
  void begin() { socketStub().listening = true; }
  void end() { socketStub().listening = false; }
  explicit operator bool() { return socketStub().listening; }
  WiFiClient available() {
    socketStub().connected = socketStub().queued;
    socketStub().queued = false;
    return {};
  }
};

inline void esp_fill_random(uint8_t *bytes, size_t count) {
  static uint8_t seed;
  memset(bytes, ++seed, count);
}
extern uint32_t now;
inline uint32_t millis() { return now; }
