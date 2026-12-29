#pragma once

#include <stddef.h>

#include "Pad.h"

// One BLE HID input report carrying a joystick or gamepad's controls.
class HidPad {
 public:
  bool load(const uint8_t* map, size_t length, uint8_t reportId, bool sparseButtons);
  bool decode(const uint8_t* bytes, size_t length, Pad& pad) const;

 private:
  enum Control { X, Y, Z, Rx, Ry, Rz, Hat, Up, Down, Right, Left, A, B,
                 ShoulderL, ShoulderR, StickL, StickR, ControlCount };
  struct Field {
    uint16_t offset;
    uint8_t width;
    int32_t minimum, maximum;
  };
  Field fields[ControlCount]{};
  uint16_t reportBytes = 0;
  bool read(Control control, const uint8_t* bytes, int32_t& value) const;
  int16_t axis(Control control, const uint8_t* bytes) const;
};
