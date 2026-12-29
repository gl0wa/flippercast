#pragma once

#include <stdint.h>

struct Pad {
  int16_t lx, ly, rx, ry;  // -1000..1000, positive right/down
  uint8_t buttons;         // pressed bits: L stick, R stick, L shoulder, R shoulder
  int batteryMv;
  bool connected;
  void setGamepadButtons(bool a, bool b, bool l3, bool r3, bool lb, bool rb) {
    buttons = (a || l3) | ((b || r3) << 1) | (lb << 2) | (rb << 3);
  }
};
