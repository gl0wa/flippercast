#pragma once
#include <stdint.h>

namespace fc {
// IPv4 values are packed most significant octet first. Never DNS-resolve a service name.
struct LocalDiscovery {
  uint32_t hosts[8]{}, scanned = 0;
  unsigned count = 0;

  void reset(uint32_t now) { count = 0; scanned = now; }

  bool add(uint32_t ip, uint16_t port, uint32_t self, uint32_t mask) {
    const bool lan = (ip >> 24) == 10 || (ip >> 16) == 0xc0a8 || (ip >> 20) == 0xac1;
    if (!lan || port != 8787 || !mask || !self || ip == self || ((ip ^ self) & mask) ||
        !(ip & ~mask) || (ip & ~mask) == ~mask || count == 8) return false;
    for (unsigned i = 0; i < count; ++i) if (hosts[i] == ip) return false;
    hosts[count++] = ip;
    return true;
  }

  bool contains(uint32_t ip, uint32_t now) const {
    if (now - scanned >= 120000) return false;
    for (unsigned i = 0; i < count; ++i) if (hosts[i] == ip) return true;
    return false;
  }
};
}  // namespace fc
