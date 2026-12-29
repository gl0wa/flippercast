#pragma once

#include <mbedtls/base64.h>
#include "Protocol.h"

namespace fc {
// One local Android offer. Only a Flipper UART request can fetch a chunk.
// The package stays on the TV until requested and is verified on Flipper.
class SdRelay {
  char hash[65]{};
  uint32_t offered = 0;
  size_t size = 0, next = 0;

  static bool digest(JsonVariantConst field) {
    return text(field, 64, 64) && strspn(field.as<const char *>(), "0123456789abcdef") == 64;
  }

  static bool envelope(JsonObjectConst doc) {
    return doc.size() == 4 && doc["v"].is<int>() && doc["v"] == 1 && digest(doc["sha256"]);
  }

 public:
  void clear() { size = next = 0; }

  bool offer(JsonObjectConst doc, uint32_t now) {
    if (!envelope(doc) || doc["type"] != "sd_offer" || !doc["size"].is<uint32_t>() ||
        doc["size"] < 1 || doc["size"] > 16384) return false;
    if (size && now - offered < 120000 && doc["sha256"] == hash) return doc["size"] == size;
    strcpy(hash, doc["sha256"].as<const char *>());
    offered = now;
    size = doc["size"].as<size_t>();
    next = 0;
    return true;
  }

  // The transport fills a bounded reply for sd_get. No UART success frame
  // is required for sd_result. Never treat a poll response as package data.
  template <class Post, class Write>
  bool request(JsonObjectConst doc, uint32_t now, Post post, Write write) {
    if (!size || now - offered >= 120000 || !envelope(doc) || doc["sha256"] != hash) return false;
    char body[160];
    if (measureJson(doc) >= sizeof body) return false;
    serializeJson(doc, body);
    if (doc["type"] == "sd_result") {
      auto status = doc["status"];
      if (!text(status, 6, 9) ||
          !(status == "rejected" || status == "failed" || (status == "installed" && next == size)))
        return false;
      if (!post(body, nullptr)) return false;
      clear();
      return true;
    }
    if (doc["type"] != "sd_get" || !doc["offset"].is<uint32_t>()) return false;
    size_t offset = doc["offset"].as<size_t>();
    if (offset > next || offset >= size) return false;

    char line[limit + 1]{};
    StaticJsonDocument<384> reply;
    if (!post(body, line) || !parse(reply, line) || reply.size() != 4 ||
        reply["type"] != "sd_data" || !reply["offset"].is<uint32_t>() ||
        reply["offset"] != offset || !text(reply["data"], 4, 320)) return false;
    const char *encoded = reply["data"];
    size_t length = strlen(encoded);
    size_t raw = 0;
    uint8_t bytes[240];
    if (length % 4 ||
        mbedtls_base64_decode(bytes, sizeof bytes, &raw, (const uint8_t *)encoded, length) ||
        !raw || raw > size - offset) return false;
    // Match Flipper's strict padding and unused-bit checks. Input strings
    // borrow line, so use a separate buffer for the canonical UART frame.
    char output[limit + 1];
    size_t written = 0;
    if (mbedtls_base64_encode((uint8_t *)output, sizeof output, &written, bytes, raw) ||
        written != length || memcmp(output, encoded, length)) return false;
    if (measureJson(reply) >= sizeof output) return false;
    serializeJson(reply, output);
    next = offset + raw;
    write(output);
    return true;
  }
};
}  // namespace fc
