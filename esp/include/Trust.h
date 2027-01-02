#pragma once
#include "Protocol.h"
#include <cstdio>
#include <strings.h>

namespace fc {
// Keep the enrollment pins separate from the signing keys. The pins are
// consulted only for empty slots. A USB reprovision replaces the entire set.
struct TrustedTV {
  char id[97];
  uint8_t key[32];

  bool valid() const {
    const uint8_t zero[32]{};
    return !id[96] && (bool(id[0]) == (memcmp(key, zero, sizeof key) != 0));
  }
};

struct Profile {
  Settings setup;
  char secondSha256[65];
  TrustedTV tv[2];
  uint8_t version;

  bool valid() const {
    if (version != 2 || !setup.valid() || secondSha256[64] ||
        !tv[0].valid() || !tv[1].valid()) return false;
    if (setup.unverified) return !secondSha256[0] && !tv[0].id[0] && !tv[1].id[0];
    if (!secondSha256[0]) return !tv[1].id[0];
    if (!hex(secondSha256, 64) || !strcasecmp(secondSha256, setup.sha256)) return false;
    return !tv[0].id[0] || !tv[1].id[0] ||
           (strcmp(tv[0].id, tv[1].id) && memcmp(tv[0].key, tv[1].key, 32));
  }

  bool read(JsonObjectConst doc) {
    *this = {};
    version = 2;
    if (doc.containsKey("secondSha256") &&
        (!Settings::copy(secondSha256, doc["secondSha256"]) || !secondSha256[0])) return false;
    return setup.read(doc) && valid();
  }

  template <class Store>
  bool load(Store &store) {
    *this = {};
    const size_t n = store.getBytesLength("setup");
    if (n == sizeof setup) {
      version = 2;
      return store.getBytes("setup", &setup, n) == n && valid();
    }
    return n == sizeof *this && store.getBytes("setup", this, n) == n && valid();
  }

  // Called exclusively after DeviceAuth verifies the nonce and the live TLS
  // certificate. A name, IP or mDNS id alone is never evidence of identity.
  template <class Store>
  bool accept(Store &store, const char *id, const uint8_t *leafHash, const uint8_t *keyHash) {
    if (!valid() || setup.unverified || !id || !*id || strlen(id) > 96) return false;
    for (const auto &known : tv) {
      if (!known.id[0]) continue;
      bool sameId = !strcmp(known.id, id);
      bool sameKey = !memcmp(known.key, keyHash, sizeof known.key);
      if (sameId || sameKey) return sameId && sameKey;
    }
    char leaf[65];
    for (int i = 0; i < 32; ++i) snprintf(leaf + i * 2, 3, "%02x", leafHash[i]);
    int slot = !strcasecmp(setup.sha256, leaf) ? 0 : !strcasecmp(secondSha256, leaf) ? 1 : -1;
    if (slot < 0 || tv[slot].id[0]) return false;
    Profile next = *this;
    strcpy(next.tv[slot].id, id);
    memcpy(next.tv[slot].key, keyHash, sizeof next.tv[slot].key);
    // One atomic NVS blob. A failed write never creates RAM-only trust.
    if (!next.valid() || store.putBytes("setup", &next, sizeof next) != sizeof next) return false;
    *this = next;
    return true;
  }
};
static_assert(sizeof(Profile) == 512, "Version the NVS record when changing its layout");
}  // namespace fc
