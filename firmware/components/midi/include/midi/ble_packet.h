#pragma once
#include <cstdint>

#include "midi/event.h"
#include "midi/parser.h"

namespace midi {

// MIDI over Bluetooth LE packets, as in the BLE-MIDI 1.0 spec. A packet is a header byte
// (bit 7 set, then the top 6 bits of a 13-bit millisecond timestamp), then messages, each
// with a timestamp byte (bit 7 set, then the low 7 bits) before its status. Running status
// may leave the status out, and SysEx can run on over several packets.
//
// Neither class knows which side of the connection it's on, so the same code serves the
// Cardputer as a peripheral now and as a central later.

// Turns packets back into events. SysEx is skipped, as StreamParser does.
class BleMidiDecoder {
 public:
  using Callback = void (*)(const Event& event, void* context);
  // Returns the number of events passed to `callback`. A packet without a valid header is
  // ignored, and returns 0.
  int decode(const uint8_t* data, int length, Callback callback, void* context);
  void reset() { parser_.reset(); }

 private:
  StreamParser parser_;  // kept between packets, for SysEx that runs on
};

// Packs events into one packet. Each message is written with its status, so a receiver
// that loses a packet loses nothing after it.
class BleMidiEncoder {
 public:
  static constexpr int kCapacity = 128;

  // The largest packet the connection takes: its ATT MTU less 3. At least 5 bytes, so one
  // message always fits.
  void setMaxPacket(int bytes);
  int maxPacket() const { return max_; }

  // Adds `e` at `timeMs` (any clock in ms; only the low 13 bits are sent). Returns false,
  // adding nothing, when it doesn't fit or its time needs a new header: send the packet,
  // clear() and add it again. Events with no BLE form (SysEx, system common) are skipped,
  // and return true.
  bool add(const Event& e, uint32_t timeMs);
  const uint8_t* data() const { return buffer_; }
  int size() const { return size_; }
  bool empty() const { return size_ == 0; }
  void clear() { size_ = 0; }

 private:
  uint8_t buffer_[kCapacity] = {};
  int size_ = 0;
  int max_ = 20;  // the 23-byte default MTU
  uint8_t headerHigh_ = 0;
};

}  // namespace midi
