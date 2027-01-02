#pragma once
#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>
#include "MediaServer.h"
#include "Protocol.h"

// UART is stop-and-wait. A hybrid package waits for each TV acknowledgement.
// Local packages are held until verified. MP3 only buffers the sliding window.
class Transfer {
  mbedtls_sha256_context hash{};
  std::unique_ptr<char[]> package;
  char expected[65]{};
  size_t total = 0, offset = 0, pending = 0;
  bool pull = false, discardGrant = false;
  bool audio = false, remote = false, waiting = false, ending = false;
  uint32_t last = 0;
  MediaServer media;
  void (*emit)(const char *);
  bool (*send)(const char *);

  void ack() {
    char line[64];
    snprintf(line, sizeof line, R"({"v":1,"type":"ack","offset":%zu})", offset);
    emit(line);
    last = millis();
    waiting = false;
  }

  void done() {
    emit(R"({"v":1,"type":"done"})");
    package.reset();
    total = 0;
    waiting = false;
  }

  bool relay(JsonDocument &out) {
    char line[512];
    if (out.overflowed() || measureJson(out) >= sizeof line) return false;
    serializeJson(out, line);
    waiting = true;
    return send(line);
  }

  bool begin(JsonObjectConst doc, bool local, IPAddress peer) {
    if (total || !doc["size"].is<uint32_t>() || !doc["size"].as<uint32_t>()) return false;
    offset = 0;
    waiting = ending = false;
    audio = doc["kind"] == "mp3";
    pull = audio && doc["seek"].is<bool>() && doc["seek"].as<bool>();
    pending = 0;
    remote = !local && !audio;
    total = doc["size"].as<uint32_t>();
    if (mbedtls_sha256_starts_ret(&hash, 0)) return false;
    if (audio) {
      if (total > 256u * 1024 * 1024) return false;
      String url = media.start(total, peer, pull);
      if (url.isEmpty()) return false;
      String msg = "{\"v\":1,\"type\":\"media\",\"url\":\"" + url + "\"}";
      if (!send(msg.c_str())) return false;
      if (pull) return true;
    } else {
      if (doc["kind"] != "package" || total > 16384 ||
          !fc::text(doc["sha256"], 64, 64) || !fc::hex(doc["sha256"] | "", 64)) return false;
      strcpy(expected, doc["sha256"].as<const char *>());
      if (remote) {
        StaticJsonDocument<256> out;
        out["v"] = 1;
        out["type"] = "begin";
        out["kind"] = "package";
        out["size"] = total;
        out["sha256"] = expected;
        return relay(out);
      }
      package.reset(new (std::nothrow) char[total + 1]);
      if (!package) return false;
    }
    ack();
    return true;
  }

  bool matches(const char *expectedHash) {
    uint8_t digest[32];
    if (mbedtls_sha256_finish_ret(&hash, digest)) return false;
    char actual[65];
    for (size_t i = 0; i < 32; ++i) snprintf(actual + i * 2, 3, "%02x", digest[i]);
    return !strcmp(actual, expectedHash);
  }

  void requestAudio() {
    // At most one grant. Reserve enough space even if TCP stops draining.
    auto &ring = media.ring;
    if (pending || !media.active() || ring.filled == ring.end) return;
    size_t count = std::min(size_t(276), ring.end - ring.filled);
    if (ring.room() < count) return;
    pending = count;
    offset = ring.filled;
    char line[80];
    snprintf(line, sizeof line, R"({"v":1,"type":"audio_get","offset":%zu,"count":%zu})",
             offset, pending);
    emit(line);
    last = millis();
  }

  bool chunk(JsonObjectConst doc) {
    if (!doc["offset"].is<uint32_t>() || doc["offset"] != offset || !fc::text(doc["data"], 4, 400))
      return false;
    const char *encoded = doc["data"];
    size_t n = 0;
    uint8_t bytes[300];
    if (strlen(encoded) % 4 ||
        mbedtls_base64_decode(bytes, sizeof bytes, &n, (const uint8_t *)encoded, strlen(encoded)) ||
        !n || n > total - offset) return false;
    if (pull) {
      if (n != pending || !fc::text(doc["sha256"], 64, 64) ||
          mbedtls_sha256_starts_ret(&hash, 0) || mbedtls_sha256_update_ret(&hash, bytes, n) ||
          !matches(doc["sha256"].as<const char *>())) return false;
      pending = 0;
      // The TV may have reconnected during this UART turn. Consume the old
      // reply but only reuse bytes that match the new request exactly.
      auto &ring = media.ring;
      if (!media.active() || offset != ring.filled || n > ring.end - offset) return true;
      return ring.append(bytes, n);
    }
    if (mbedtls_sha256_update_ret(&hash, bytes, n)) return false;
    if (audio) {
      if (!media.ring.append(bytes, n)) return false;
    } else if (package) memcpy(package.get() + offset, bytes, n);
    offset += n;
    if (remote) {
      StaticJsonDocument<160> out;
      out["v"] = 1;
      out["type"] = "chunk";
      out["offset"] = offset - n;
      out["data"] = encoded;
      return relay(out);
    }
    if (audio && media.ring.room() < std::min(size_t(300), total - offset)) waiting = true;
    else ack();
    return true;
  }

  bool finish(JsonObjectConst doc) {
    if (pull || offset != total || !matches(audio ? (doc["sha256"] | "") : expected)) return false;
    if (remote) {
      ending = waiting = true;
      return send(R"({"v":1,"type":"end"})");
    }
    if (package) {
      package[total] = 0;
      if (memchr(package.get(), 0, total)) return false;
      StaticJsonDocument<160> out;
      out["v"] = 1;
      out["type"] = "package";
      out["raw"] = static_cast<const char *>(package.get());
      size_t length = measureJson(out);
      String body;
      if (out.overflowed() || !body.reserve(length) || serializeJson(out, body) != length ||
          !send(body.c_str())) return false;
    }
    done();
    return true;
  }

 public:
  Transfer(void (*output)(const char *), bool (*transmit)(const char *)) : emit(output), send(transmit) {
    mbedtls_sha256_init(&hash);
  }

  void cancel(bool report = true) {
    media.close();
    package.reset();
    if (total && remote) send(R"({"v":1,"type":"abort"})");
    total = pending = 0;
    waiting = pull = false;
    if (report) emit(R"({"v":1,"type":"error","code":"transfer","message":"Transfer failed"})");
  }

  // Stop issuing grants before the play/close request reaches the UART.
  // The previous grant's reply may already be on the wire ahead of abort
  // or begin. Never append those bytes to the replacement stream.
  void stopAudio() {
    if (!audio || (!total && !media.ring.total)) return;
    discardGrant = pull && pending;
    cancel(false);
  }

  void request(JsonObjectConst doc, bool local, IPAddress peer) {
    if (discardGrant) {
      discardGrant = false;
      if (doc["type"] == "chunk") return;
    }
    last = millis();
    if (doc["type"] == "abort") return cancel(false);
    if (doc["type"] == "begin") {
      if (!begin(doc, local, peer)) cancel();
    } else if (!total || waiting || !(doc["type"] == "chunk" ? chunk(doc) : finish(doc))) cancel();
  }

  void receipt(JsonObjectConst doc) {
    if (!total || !remote) return;
    if (waiting && ending && doc["type"] == "done") done();
    else if (waiting && !ending && doc["type"] == "ack" && doc["offset"] == offset) ack();
    else cancel();
  }

  void poll(bool playing) {
    if (!playing) {
      if (total || media.ring.total) cancel(total != 0);
      return;
    }
    bool streaming = media.active();
    media.poll();
    if (!total) return;
    if (pull) {
      if (pending && millis() - last > 10000) return cancel();
      if (!media.ring.total) {
        if (streaming || pending) return cancel();
        cancel(false);
        return emit(R"({"v":1,"type":"audio_closed"})");
      }
      requestAudio();
      // The TV may still be draining a buffered range with no UART reads.
      // Keep the file open without extending the HTTP inactivity deadline.
      if (!pending && millis() - last >= 30000) {
        emit(R"({"v":1,"type":"audio_alive"})");
        last = millis();
      }
      return;
    }
    if (millis() - last > (audio ? 58000u : 10000u) || (audio && !media.ring.total))
      return cancel();
    if (waiting && audio && media.ring.room() >= std::min(size_t(300), total - offset)) ack();
  }
};
