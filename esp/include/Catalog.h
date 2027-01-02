#pragma once
#include "Protocol.h"

namespace fc {
namespace catalog {
constexpr size_t maxBytes = 500;
// Zero-copy parse. The largest shape is seven page fields and four
// two-field objects, each of which also occupies an array slot.
constexpr size_t capacity = JSON_OBJECT_SIZE(7) + JSON_ARRAY_SIZE(4) + 4 * JSON_OBJECT_SIZE(2);
static_assert(capacity <= 768, "UART document too small for a full music page");
static_assert(JSON_OBJECT_SIZE(6) <= 640, "Cast document too small for a request");

inline bool id(JsonVariantConst n) { return n.is<uint16_t>() && n != 0; }

inline bool digest(JsonVariantConst field) {
  return text(field, 64, 64) && strspn(field.as<const char *>(), "0123456789abcdef") == 64;
}

// Literal UTF-8 only. Reject non-scalar and overlong sequences, path
// separators, JSON escapes, control characters and bidi overrides/isolates.
inline bool title(JsonVariantConst field) {
  if (!text(field, 1, 64)) return false;
  auto p = reinterpret_cast<const uint8_t *>(field.as<const char *>());
  while (*p) {
    uint32_t c = *p++;
    if (c < 128) {
      if (c < 32 || c == 127 || c == '"' || c == '\\' || c == '/') return false;
      continue;
    }
    if (c < 0xc2 || c > 0xf4) return false;
    unsigned count = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    c &= 0x7f >> (count + 1);
    for (unsigned i = 0; i < count; ++i) {
      if ((*p & 0xc0) != 0x80) return false;
      c = (c << 6) | (*p++ & 63);
    }
    if (c < 0xa0 || (count == 2 && c < 0x800) || (count == 3 && c < 0x10000) ||
        (c >= 0xd800 && c <= 0xdfff) || c > 0x10ffff || c == 0x061c ||
        (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) ||
        (c >= 0x2060 && c <= 0x206f) || c == 0xfeff) return false;
  }
  return true;
}

inline bool request(JsonObjectConst doc) {
  auto command = doc["command"];
  if (doc["type"] != "request" || !text(command, 4, 6)) return false;
  if (doc["action"] == "music" && id(doc["seq"])) {
    if (command == "close") return doc.size() == 5;
    return doc.size() == 6 && ((command == "list" && doc["page"].is<uint16_t>()) ||
                               (command == "play" && id(doc["id"])));
  }
  return doc["action"] == "library" && doc.size() == 5 &&
         ((command == "list" && doc["page"].is<uint16_t>()) ||
          ((command == "save" || command == "remove") && digest(doc["sha256"])));
}

inline bool reply(JsonObjectConst doc) {
  auto status = doc["status"];
  if (!text(status, 4, 11)) return false;
  if (status == "page" && (!doc["page"].is<uint16_t>() || !doc["more"].is<bool>())) return false;
  if (doc["type"] == "music" && id(doc["seq"])) {
    if (status != "page")
      return doc.size() == 4 && (status == "waiting" || status == "denied" || status == "busy" ||
          status == "missing" || status == "error" || status == "playing" ||
          status == "closed" || status == "unsupported");
    auto items = doc["items"].as<JsonArrayConst>();
    if (doc.size() != 7 || items.isNull() || items.size() > 4) return false;
    for (auto item : items)
      if (!item.is<JsonObjectConst>() || item.size() != 2 || !id(item["id"]) ||
          !title(item["title"])) return false;
    return true;
  }
  if (doc["type"] != "library") return false;
  if (status != "page")
    return doc.size() == 4 && (status == "saved" || status == "removed" || status == "error") &&
           digest(doc["sha256"]);
  auto hashes = doc["hashes"].as<JsonArrayConst>();
  if (doc.size() != 6 || hashes.isNull() || hashes.size() > 5) return false;
  for (auto hash : hashes) if (!digest(hash)) return false;
  return true;
}

// ArduinoJson accepts duplicate keys and some non-JSON syntax. Compare the
// validated, compact rendering with the original before forwarding. All
// allowed strings are literal and escape-free. Ignore inter-token whitespace.
inline bool encode(const JsonDocument &doc, const uint8_t *raw, size_t length,
                   char (&out)[maxBytes + 1]) {
  if (length > maxBytes || doc.overflowed() || measureJson(doc) > maxBytes) return false;
  size_t size = serializeJson(doc, out);
  bool quoted = false;
  size_t pos = 0;
  for (size_t i = 0; i < length; ++i) {
    if (!quoted && strchr(" \t\r\n", raw[i])) continue;
    if (pos == size || raw[i] == '\\' || raw[i] != uint8_t(out[pos++])) return false;
    if (raw[i] == '"') quoted = !quoted;
  }
  return pos == size;
}
}  // namespace catalog
}  // namespace fc
