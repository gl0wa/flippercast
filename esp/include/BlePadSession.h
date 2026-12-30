#pragma once

#include <mutex>
#include "Pad.h"

// Shared by the radio worker, NimBLE callbacks and the main loop. Never
// hold this lock over a BLE or NVS call. Zero denotes no window/attempt.
class BlePadSession {
  using Lock = std::lock_guard<std::mutex>;
  std::mutex mutex;
  uint32_t sequence = 0, opened = 0, pairing = 0, attempt = 0;
  bool saved = false, validated = false, playing = false, forgetting = false, failed = false;
  Pad latest{};

  uint32_t next() {
    if (++sequence == 0) ++sequence;
    return sequence;
  }

  void resetInput() {
    attempt = 0;
    latest = {};
    validated = playing = false;
  }

  void expire(uint32_t now) {
    if (pairing && int32_t(now - opened) >= 30000) {
      pairing = 0;
      resetInput();
    }
  }

public:
  void setSaved(bool bonded) {
    Lock lock(mutex);
    saved = bonded;
  }

  bool pair(uint32_t now) {
    Lock lock(mutex);
    if (failed || forgetting || validated || playing) return false;
    expire(now);
    if (!pairing) {
      resetInput(); // Preempt any reconnect already in progress.
      opened = now;
      pairing = next();
    }
    return true;
  }

  void cancel() {
    Lock lock(mutex);
    if (!pairing) return;
    pairing = 0;
    resetInput();
  }

  void forget() {
    Lock lock(mutex);
    forgetting = true;
    pairing = 0;
    resetInput();
  }

  bool needsForget() {
    Lock lock(mutex);
    return forgetting;
  }

  void forgotten() {
    Lock lock(mutex);
    saved = forgetting = failed = false;
  }

  void fail() {
    Lock lock(mutex);
    failed = true;
    pairing = 0;
    resetInput();
  }

  uint32_t window(uint32_t now) {
    Lock lock(mutex);
    expire(now);
    return pairing;
  }

  // Check the window again after blocking scan/bond lookup.
  uint32_t begin(uint32_t window, uint32_t now) {
    Lock lock(mutex);
    expire(now);
    if (failed || forgetting || attempt || window != pairing || (!window && !saved)) return 0;
    attempt = next();
    return attempt;
  }

  bool active(uint32_t id, uint32_t now) {
    Lock lock(mutex);
    expire(now);
    return id && id == attempt;
  }

  void report(uint32_t id, const Pad &pad) {
    Lock lock(mutex);
    if (id && id == attempt) latest = pad;
  }

  // Claim a validated report before persisting a candidate. Until this
  // point cancel and timeout can still invalidate the whole attempt.
  bool validate(uint32_t id, uint32_t now) {
    Lock lock(mutex);
    expire(now);
    if (!id || id != attempt || !latest.connected) return false;
    validated = true;
    pairing = 0;
    return true;
  }

  bool play(uint32_t id) {
    Lock lock(mutex);
    if (!id || id != attempt || !validated || !latest.connected) return false;
    validated = false;
    playing = true;
    return true;
  }

  void disconnect() {
    Lock lock(mutex);
    resetInput();
  }

  Pad read() {
    Lock lock(mutex);
    return playing ? latest : Pad{};
  }

  const char *status(uint32_t now) {
    Lock lock(mutex);
    expire(now);
    if (failed) return "failed";
    if (forgetting) return "forgetting";
    if (playing) return "connected";
    if (validated || (pairing && attempt)) return "connecting";
    if (pairing) return "pairing";
    return saved ? "reconnecting" : "idle";
  }
};
