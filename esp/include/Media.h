#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <memory>

namespace fc {
// Retain a sliding rewind window, but never overwrite an unread byte.
class Ring {
 public:
  static constexpr size_t capacity = 16384;
  size_t cursor = 0, filled = 0, total = 0, end = 0;
  bool start(size_t size) {
    cursor = filled = 0;
    total = end = size;
    data.reset(new (std::nothrow) uint8_t[capacity]);
    return data != nullptr;
  }
  void clear() { data.reset(); total = 0; }
  size_t room() const { return capacity - (filled - cursor); }
  bool append(const uint8_t *src, size_t count) {
    if (!data || count > room() || count > total - filled) return false;
    for (size_t i = 0; i < count; ++i) data[filled++ % capacity] = *src++;
    return true;
  }
  bool seek(size_t at, size_t last, bool refill = false) {
    if (at > last || last >= total) return false;
    // A pull request owns a fresh contiguous run. Old bytes in the allocation
    // are never visible, even for a nearby backward seek after a distant jump.
    if (refill) filled = at;
    else if (at > filled || filled - at > capacity) return false;
    cursor = at;
    end = last + 1;
    return true;
  }
  size_t available() const { return std::min(std::min(end, filled) - cursor, capacity - cursor % capacity); }
  const uint8_t *next() const { return data.get() + cursor % capacity; }

 private:
  std::unique_ptr<uint8_t[]> data;
};
}  // namespace fc
