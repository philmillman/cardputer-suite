#pragma once
#include <cstdint>

namespace midi {

enum Status : uint8_t {
  kNoteOff = 0x80,
  kNoteOn = 0x90,
  kPolyPressure = 0xA0,
  kControlChange = 0xB0,
  kProgramChange = 0xC0,
  kChannelPressure = 0xD0,
  kPitchBend = 0xE0,
  kClock = 0xF8,
  kStart = 0xFA,
  kContinue = 0xFB,
  kStop = 0xFC,
  kActiveSensing = 0xFE,
  kSystemReset = 0xFF,
};

enum Cc : uint8_t {
  kCcModWheel = 1,
  kCcDataEntryMsb = 6,
  kCcDataEntryLsb = 38,
  kCcSustain = 64,
  kCcBrightness = 74,
  kCcRpnLsb = 100,
  kCcRpnMsb = 101,
  kCcAllSoundOff = 120,
  kCcAllNotesOff = 123,
};

// One channel or realtime message. Sysex is not represented: nothing in this
// firmware consumes it, so the parsers drop it.
struct Event {
  uint8_t status = 0;
  uint8_t d1 = 0;
  uint8_t d2 = 0;

  uint8_t type() const { return status >= 0xF0 ? status : status & 0xF0; }
  uint8_t channel() const { return status & 0x0F; }
  bool isRealtime() const { return status >= 0xF8; }
  // A note-on with velocity 0 is a note-off on the wire.
  bool isNoteOn() const { return type() == kNoteOn && d2 > 0; }
  bool isNoteOff() const {
    return type() == kNoteOff || (type() == kNoteOn && d2 == 0);
  }
  // Pitch bend as -8192..8191.
  int bendValue() const { return ((d2 << 7) | d1) - 8192; }

  bool operator==(const Event& o) const {
    return status == o.status && d1 == o.d1 && d2 == o.d2;
  }

  static Event noteOn(uint8_t ch, uint8_t note, uint8_t vel) {
    return {static_cast<uint8_t>(kNoteOn | (ch & 0x0F)), note, vel};
  }
  static Event noteOff(uint8_t ch, uint8_t note) {
    return {static_cast<uint8_t>(kNoteOff | (ch & 0x0F)), note, 0};
  }
  static Event cc(uint8_t ch, uint8_t num, uint8_t val) {
    return {static_cast<uint8_t>(kControlChange | (ch & 0x0F)), num, val};
  }
  static Event bend(uint8_t ch, int value) {
    int v = value + 8192;
    v = v < 0 ? 0 : (v > 16383 ? 16383 : v);
    return {static_cast<uint8_t>(kPitchBend | (ch & 0x0F)),
            static_cast<uint8_t>(v & 0x7F), static_cast<uint8_t>(v >> 7)};
  }
  static Event realtime(uint8_t status) { return {status, 0, 0}; }
};

class Sink {
 public:
  virtual ~Sink() = default;
  virtual void send(const Event& e) = 0;
};

}  // namespace midi
