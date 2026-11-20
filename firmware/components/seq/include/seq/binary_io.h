#pragma once
#include <cstdint>

namespace seq {

// Little-endian fields, one at a time, for project files that don't depend on struct
// layout. Shared by Bay Mud's sequencer and Sistra Cardputer.

// Counts when `out` is null, so a first pass can size the buffer.
struct Writer {
  uint8_t* out;
  int n = 0;
  void u8(uint8_t v) {
    if (out) out[n] = v;
    ++n;
  }
  void u16(uint16_t v) {
    u8(static_cast<uint8_t>(v));
    u8(static_cast<uint8_t>(v >> 8));
  }
  void u32(uint32_t v) {
    u16(static_cast<uint16_t>(v));
    u16(static_cast<uint16_t>(v >> 16));
  }
};

// Stops being ok at the end of the data or at a value out of range, and then reads zeros.
struct Reader {
  const uint8_t* data;
  int size;
  int n = 0;
  bool ok = true;
  uint8_t u8() {
    if (n >= size) {
      ok = false;
      return 0;
    }
    return data[n++];
  }
  uint16_t u16() {
    const uint16_t lo = u8();
    return static_cast<uint16_t>(lo | (u8() << 8));
  }
  uint32_t u32() {
    const uint32_t lo = u16();
    return lo | (static_cast<uint32_t>(u16()) << 16);
  }
  // Reads a byte that must be below `limit`.
  uint8_t below(uint8_t limit) {
    const uint8_t v = u8();
    if (v >= limit) ok = false;
    return v;
  }
};

}  // namespace seq
