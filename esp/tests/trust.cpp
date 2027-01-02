#include "Trust.h"
#include <cassert>
#include <string>

struct Memory {
  std::string bytes;
  bool fail = false;
  unsigned writes = 0;
  size_t getBytesLength(const char *) { return bytes.size(); }
  size_t getBytes(const char *, void *data, size_t n) {
    assert(n == bytes.size());
    memcpy(data, bytes.data(), n);
    return n;
  }
  size_t putBytes(const char *, const void *data, size_t n) {
    if (fail) return 0;
    ++writes;
    bytes.assign(static_cast<const char *>(data), n);
    return n;
  }
};

int main() {
  Memory store;
  uint8_t leaf[32], renewed[32], key[32], other[32];
  memset(leaf, 0xab, 32);
  memset(renewed, 0xcd, 32);
  memset(key, 1, 32);
  memset(other, 2, 32);
  fc::Profile profile{}, loaded{};
  StaticJsonDocument<512> doc;
  doc["appId"] = "1234abcd";
  doc["ssid"] = "demo";
  doc["password"] = "";
  std::string pin;
  for (int i = 0; i < 32; ++i) pin += "AB";
  doc["sha256"] = pin.c_str();
  auto configure = [&] { return profile.read(doc.as<JsonObjectConst>()); };
  assert(configure());
  store.bytes.assign(reinterpret_cast<const char *>(&profile.setup), sizeof(fc::Settings));
  assert(loaded.load(store));  // exact dev.7 image
  assert(!loaded.accept(store, "screen", renewed, key));
  assert(!loaded.accept(store, "", leaf, key));
  assert(!loaded.accept(store, std::string(97, 'a').c_str(), leaf, key));
  store.fail = true;
  assert(!loaded.accept(store, "screen", leaf, key));
  assert(!loaded.accept(store, "screen", renewed, key));
  store.fail = false;
  assert(loaded.accept(store, "screen", leaf, key));
  assert(profile.load(store));
  assert(profile.accept(store, "screen", renewed, key));
  assert(!profile.accept(store, "screen", leaf, other));
  assert(!profile.accept(store, "screen", renewed, other));
  assert(!profile.accept(store, "alias", leaf, key));
  assert(!profile.accept(store, "alias", leaf, other));
  assert(store.writes == 1);
  store.bytes.pop_back();
  assert(!loaded.load(store));

  doc["secondSha256"] = "";
  assert(!configure());
  doc["secondSha256"] = pin.c_str();
  assert(!configure());
  std::string second;
  for (int i = 0; i < 32; ++i) second += "cd";
  doc["secondSha256"] = second.c_str();
  assert(configure());
  assert(profile.accept(store, "two", renewed, other));
  assert(profile.accept(store, "one", leaf, key));
  assert(loaded.load(store));
  assert(!loaded.accept(store, "one", renewed, other));
  assert(!loaded.accept(store, "two", leaf, key));
  assert(loaded.accept(store, "one", renewed, key));
  assert(loaded.accept(store, "two", leaf, other));
  assert(store.writes == 3);
  assert(configure());  // re-provision resets both previously trusted keys
  assert(!profile.tv[0].id[0] && !profile.tv[1].id[0]);
  doc.remove("sha256");
  doc["unverified"] = true;
  assert(!configure());
  doc.remove("secondSha256");
  assert(configure());
  assert(!profile.accept(store, "one", leaf, key));
}
