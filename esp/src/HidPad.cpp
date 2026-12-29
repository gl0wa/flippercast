#include "HidPad.h"

namespace {
constexpr unsigned MaxMapBytes = 512;
constexpr unsigned MaxReportBits = 512;
constexpr unsigned MaxUsages = 32;

struct Globals {
  uint32_t page = 0, size = 0, count = 0;
  uint8_t id = 0;
  int32_t min = 0, max = 0;
};
struct Usages {
  uint32_t list[MaxUsages]{};
  unsigned count = 0;
  uint32_t min = 0, max = 0;
  bool hasMin = false, hasMax = false;

  uint32_t at(unsigned i) const {
    if (i < count) return list[i];
    if (hasMin && hasMax && max >= min && i - count <= max - min) return min + i - count;
    return count ? list[count - 1] : 0;
  }
  void clear() {
    count = 0;
    hasMin = hasMax = false;
  }
};

int32_t signedValue(uint32_t value, unsigned bits) {
  if (bits < 32 && (value & (1u << (bits - 1)))) value |= ~0u << bits;
  return static_cast<int32_t>(value);
}
}  // namespace

bool HidPad::load(const uint8_t* map, size_t length, uint8_t reportId, bool sparseButtons) {
  *this = HidPad{};
  if (!map || !length || length > MaxMapBytes) return false;

  Globals g, stack[4];
  Usages local;
  unsigned stackDepth = 0, depth = 0, gameDepth = 0, offset = 0;
  for (size_t pos = 0; pos < length;) {
    uint8_t prefix = map[pos++];
    if (prefix == 0xfe) return false;  // Long items are outside the supported subset.
    unsigned size = prefix & 3;
    if (size == 3) size = 4;
    if (size > length - pos) return false;
    uint32_t value = 0;
    for (unsigned i = 0; i < size; i++) value |= uint32_t(map[pos++]) << (8 * i);
    const int32_t integer = size ? signedValue(value, 8 * size) : 0;
    switch (prefix & 0xfc) {
      case 0x04: g.page = value; break;  // Usage Page
      case 0x14: g.min = integer; break;
      case 0x24: g.max = g.min < 0 ? integer : static_cast<int32_t>(value); break;
      case 0x74: g.size = value; break;
      case 0x84:
        if (!value || value > 255) return false;
        g.id = value;
        break;
      case 0x94: g.count = value; break;
      case 0xa4:
        if (stackDepth == 4) return false;
        stack[stackDepth++] = g;
        break;
      case 0xb4:
        if (!stackDepth) return false;
        g = stack[--stackDepth];
        break;
      case 0x08:
        if (local.count < MaxUsages) local.list[local.count++] = size == 4 ? value : (g.page << 16) | value;
        break;
      case 0x18:
        local.min = size == 4 ? value : (g.page << 16) | value;
        local.hasMin = true;
        break;
      case 0x28:
        local.max = size == 4 ? value : (g.page << 16) | value;
        local.hasMax = true;
        break;
      case 0xa0:
        ++depth;
        if (value == 1 && (local.at(0) == 0x10004 || local.at(0) == 0x10005)) gameDepth = depth;
        break;
      case 0xc0:
        if (!depth) return false;
        if (depth == gameDepth) gameDepth = 0;
        --depth;
        break;
      case 0x80:  // Input, including padding and unsupported controls.
        if (g.id != reportId) break;
        if (!g.size || g.size > 32 || g.count > (MaxReportBits - offset) / g.size) return false;
        if (gameDepth && (value & 7) == 2 && g.size <= 16 && g.max >= g.min) {
          for (unsigned i = 0; i < g.count; i++) {
            const uint32_t usage = local.at(i);
            Control control = ControlCount;
            if (usage >= 0x10030 && usage <= 0x10035) control = Control(usage - 0x10030);
            else if (usage == 0x10039) control = Hat;
            else if (usage >= 0x10090 && usage <= 0x10093) control = Control(Up + usage - 0x10090);
            else if (usage == 0x90001) control = A;
            else if (usage == 0x90002) control = B;
            else if (usage == (sparseButtons ? 0x90007u : 0x90005u)) control = ShoulderL;
            else if (usage == (sparseButtons ? 0x90008u : 0x90006u)) control = ShoulderR;
            else if (usage == (sparseButtons ? 0x9000eu : 0x9000bu)) control = StickL;
            else if (usage == (sparseButtons ? 0x9000fu : 0x9000cu)) control = StickR;
            if (control != ControlCount && !fields[control].width)
              fields[control] = {uint16_t(offset + i * g.size), uint8_t(g.size), g.min, g.max};
          }
        }
        offset += g.size * g.count;
        break;
    }
    if ((prefix & 0x0c) == 0) local.clear(); // Main items consume local state.
  }
  if (depth || stackDepth) return false;
  if (!(fields[X].width && fields[Y].width) && !fields[Hat].width &&
      !(fields[Up].width && fields[Down].width && fields[Left].width && fields[Right].width)) return false;
  reportBytes = (offset + 7) / 8;
  return true;
}

bool HidPad::read(Control control, const uint8_t* bytes, int32_t& value) const {
  const Field& f = fields[control];
  if (!f.width) return false;
  uint32_t raw = 0;
  for (unsigned bit = 0; bit < f.width; bit++) {
    unsigned index = f.offset + bit;
    raw |= uint32_t((bytes[index / 8] >> (index % 8)) & 1u) << bit;
  }
  value = f.minimum < 0 ? signedValue(raw, f.width) : int32_t(raw);
  return value >= f.minimum && value <= f.maximum;
}

int16_t HidPad::axis(Control control, const uint8_t* bytes) const {
  int32_t n;
  const Field& f = fields[control];
  if (!read(control, bytes, n) || f.minimum == f.maximum) return 0;
  int64_t span = int64_t(f.maximum) - f.minimum;
  return (int64_t(n - int64_t(f.minimum)) * 2000 + span / 2) / span - 1000;
}

bool HidPad::decode(const uint8_t* bytes, size_t length, Pad& pad) const {
  if (!bytes || !reportBytes || length != reportBytes) return false;
  const auto pressed = [&](Control c) {
    int32_t n;
    return read(c, bytes, n) && n > fields[c].minimum;
  };
  pad = {};
  pad.connected = true;
  pad.lx = axis(X, bytes);
  pad.ly = axis(Y, bytes);
  if (fields[Rx].width && fields[Ry].width) {
    pad.rx = axis(Rx, bytes);
    pad.ry = axis(Ry, bytes);
  } else {
    pad.rx = axis(Z, bytes);
    pad.ry = axis(Rz, bytes);
  }
  int32_t hat;
  if (read(Hat, bytes, hat)) {
    const int32_t direction = hat - fields[Hat].minimum;
    static constexpr int16_t xs[] = {0, 1000, 1000, 1000, 0, -1000, -1000, -1000};
    static constexpr int16_t ys[] = {-1000, -1000, 0, 1000, 1000, 1000, 0, -1000};
    if (direction >= 0 && direction < 8) {
      pad.lx = xs[direction];
      pad.ly = ys[direction];
    }
  }
  if (pressed(Left) || pressed(Right)) pad.lx = pressed(Right) ? 1000 : -1000;
  if (pressed(Up) || pressed(Down)) pad.ly = pressed(Down) ? 1000 : -1000;
  pad.setGamepadButtons(pressed(A), pressed(B), pressed(StickL), pressed(StickR),
                        pressed(ShoulderL), pressed(ShoulderR));
  return true;
}
