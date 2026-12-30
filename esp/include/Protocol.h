#pragma once

#include <ArduinoJson.h>
#include <cstring>

namespace fc {
constexpr size_t limit = 511;
constexpr char channel[] = "urn:x-cast:org.flippercast.v1";

class Lines {
  char line[limit + 1]{};
  size_t used = 0;
  bool bad = false;

 public:
  template <class Handler>
  void push(char c, Handler handle) {
    if (c != '\n') {
      if (!c || used == limit) bad = true;
      else line[used++] = c;
      return;
    }
    if (used && line[used - 1] == '\r') --used;
    line[used] = 0;
    if (bad || strchr(line, '\r')) handle(nullptr);
    else if (used) handle(line);
    memset(line, 0, sizeof line);
    bad = false;
    used = 0;
  }
};

inline bool text(JsonVariantConst field, size_t min, size_t max) {
  JsonString s = field.as<JsonString>();
  return s && s.size() >= min && s.size() <= max && strlen(s.c_str()) == s.size();
}

inline bool hex(const char *s, size_t n) {
  return s && strlen(s) == n && strspn(s, "abcdefABCDEF0123456789") == n;
}

inline bool key(const char *name) {
  for (auto k : {"up", "down", "left", "right", "ok", "back", "play", "pause", "playpause", "next", "previous"})
    if (!strcmp(name, k)) return true;
  return false;
}

// ArduinoJson stops after the first object. Reject concatenated objects and
// raw control bytes, including embedded NULs, before any dispatch.
inline bool singleObject(const char *s, size_t length) {
  unsigned depth = 0;
  bool quoted = false, escaped = false;
  if (!length || *s != '{') return false;
  for (size_t i = 0; i < length; ++i) {
    const char c = s[i];
    if ((unsigned char)c < 32 && c != '\t' && c != '\n' && c != '\r') return false;
    if (quoted) {
      if (escaped) escaped = false;
      else if (c == '\\') escaped = true;
      else if (c == '"') quoted = false;
    } else if (c == '"') quoted = true;
    else if (c == '{' || c == '[') {
      if (++depth > 24) return false;
    } else if (c == '}' || c == ']') {
      if (!depth || (--depth == 0 && c != '}')) return false;
    } else if (!depth && !strchr(" \t\r\n", c)) return false;
    if (!depth) {
      for (++i; i < length; ++i)
        if (!s[i] || !strchr(" \t\r\n", s[i])) return false;
      return true;
    }
  }
  return false;
}

inline bool parse(JsonDocument &doc, char *line) {
  return line && singleObject(line, strlen(line)) &&
         !deserializeJson(doc, line, DeserializationOption::NestingLimit(5)) &&
         doc["v"].is<int>() && doc["v"] == 1 && text(doc["type"], 1, 24);
}

struct Settings {
  char ssid[33], password[64], appId[9], sha256[65], host[16];
  uint8_t unverified;
  bool local() const { return host[0]; }

  bool automatic() const { return strcmp(host, "auto") == 0; }

  bool switchTo(const char *mode) {
    if (!local() && !strcmp(mode, "local")) strcpy(host, "auto");
    else if (automatic() && *appId && !strcmp(mode, "hybrid")) host[0] = 0;
    else return false;
    return valid();
  }

  bool valid() const {
    if (ssid[32] || !ssid[0] || password[63] || appId[8] || sha256[64] || host[15] ||
        (*password && strlen(password) < 8)) return false;
    if (automatic()) return true;
    if (local()) {
      unsigned a, b, c, d;
      char extra;
      return sscanf(host, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) == 4 &&
             (a == 10 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b <= 31)) &&
             b <= 255 && c <= 255 && d <= 255 && strspn(host, "0123456789.") == strlen(host);
    }
    return hex(appId, 8) && (unverified == 1 ? !*sha256 : hex(sha256, 64));
  }

  template <size_t N>
  static bool copy(char (&out)[N], JsonVariantConst field) {
    if (!text(field, 0, N - 1)) return false;
    strcpy(out, field.as<const char *>());
    return true;
  }

  bool read(JsonObjectConst doc) {
    *this = {};
    if (!copy(ssid, doc["ssid"]) || !copy(password, doc["password"])) return false;
    if (doc["mode"] == "local")
      return copy(host, doc["host"]) && local() && valid();
    if (doc.containsKey("mode") && doc["mode"] != "hybrid") return false;
    if (!copy(appId, doc["appId"])) return false;
    unverified = doc["unverified"].is<bool>() && doc["unverified"].as<bool>();
    if (doc.containsKey("sha256") && !copy(sha256, doc["sha256"])) return false;
    return valid();
  }
};

struct Survey {
  unsigned counts[14]{};
  int peak[14]{};
  void add(int channel, int dbm) {
    if (channel < 1 || channel > 14 || dbm >= 0 || dbm < -127) return;
    unsigned i = channel - 1;
    if (!counts[i]++ || dbm > peak[i]) peak[i] = dbm;
  }
  void write(JsonArray channels) const {
    for (unsigned i = 0; i < 14; ++i) {
      if (!counts[i]) continue;
      auto row = channels.createNestedArray();
      row.add(i + 1);
      row.add(counts[i]);
      row.add(peak[i]);
    }
  }
};
}  // namespace fc
