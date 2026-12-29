#pragma once
#include <string>
#include <cstdint>

// Minimal types for testing Transfer without a radio or Arduino runtime.
struct WiFiClient {};
struct WiFiServer { WiFiServer(unsigned, unsigned) {} };
struct IPAddress {};
struct String : std::string {
  using std::string::string;
  String(std::string s) : std::string(s) {}
  bool isEmpty() const { return empty(); }
  bool reserve(size_t n) { std::string::reserve(n); return true; }
};
static uint32_t now;
inline uint32_t millis() { return now; }
