#pragma once
#include <cstddef>
#include <cstdint>

#include "midi/event.h"

namespace midi {

// Byte-stream parser for DIN MIDI: running status, realtime bytes interleaved
// inside other messages, and sysex skipping.
class StreamParser {
 public:
  // Returns true when `byte` completes `out`.
  bool feed(uint8_t byte, Event& out);
  void reset();

 private:
  uint8_t status_ = 0;
  uint8_t d1_ = 0;
  bool haveD1_ = false;
  bool inSysex_ = false;
};

// USB-MIDI 1.0 event packets (4 bytes: cable/CIN, then up to 3 MIDI bytes).
// Returns true when the packet holds a channel or realtime message. Sysex and
// system-common packets return false.
bool decodeUsbPacket(const uint8_t packet[4], Event& out, uint8_t* cable = nullptr);
// Returns false for events that have no packet form here.
bool encodeUsbPacket(const Event& e, uint8_t packet[4], uint8_t cable = 0);

}  // namespace midi
