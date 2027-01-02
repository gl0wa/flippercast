#pragma once
#include <cstring>
#include <string>

struct Preferences {
  std::string blob;
  unsigned writes = 0;
  bool begin(const char *name) { return !strcmp(name, "flippercast"); }
  size_t getBytesLength(const char *key) { return !strcmp(key, "setup") ? blob.size() : 0; }
  size_t getBytes(const char *key, void *out, size_t size) {
    if (getBytesLength(key) != size) return 0;
    memcpy(out, blob.data(), size);
    return size;
  }
  size_t putBytes(const char *, const void *data, size_t size) {
    ++writes;
    blob.assign(static_cast<const char *>(data), size);
    return size;
  }
};
