#pragma once

#include <ArduinoJson.h>
#include "Pad.h"

class BlePadEvents {
  uint32_t lastSent = 0;
  Pad sent{};
  bool wasPlaying = false;

public:
  bool update(uint32_t now, bool playing, const Pad &p, JsonDocument &doc) {
    const bool changed = sent.connected != p.connected || sent.buttons != p.buttons ||
        sent.lx != p.lx || sent.ly != p.ly || sent.rx != p.rx || sent.ry != p.ry;
    const bool joined = !wasPlaying && playing;
    wasPlaying = playing;
    // Refresh held directions for repeat. Also synchronize a neutral slot
    // on TV join if the controller disconnected while the TV was away.
    const bool held = abs(p.lx) > 550 || abs(p.ly) > 550;
    const bool refresh = now - lastSent >= (held ? 200u : 1000u);
    if (!changed && !joined && !(p.connected && refresh)) return false;
    lastSent = now;
    sent = p;
    doc["v"] = 1;
    doc["type"] = "pad";
    doc["player"] = 2;
    doc["connected"] = p.connected;
    auto axes = doc.createNestedArray("axes");
    for (int16_t axis : {p.lx, p.ly, p.rx, p.ry}) axes.add(axis);
    doc["buttons"] = p.buttons;
    return true;
  }
};
