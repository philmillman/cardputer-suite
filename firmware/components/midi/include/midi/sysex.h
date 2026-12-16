#pragma once
#include <cstdint>

namespace midi {

// The largest SysEx message the 16n/8mu editors use is 122 bytes. Leave room for a
// little more, so a diagnostic can show something useful from another device.
constexpr int kMaxSysexBytes = 256;
constexpr int kMaxUsbSysexPackets = (kMaxSysexBytes + 2) / 3;

enum class SysexFeed : uint8_t {
  Ignored,   // not SysEx, or a system-common message while no SysEx is open
  Partial,   // part of a SysEx message, still waiting for its end
  Complete,  // the last packet arrived; data() and length() hold the message
};

// Reassembles a SysEx message from USB-MIDI event packets. The message includes its
// leading 0xF0 and closing 0xF7.
class SysexAssembler {
 public:
  SysexFeed feed(const uint8_t packet[4]);
  const uint8_t* data() const { return data_; }
  int length() const { return length_; }
  bool active() const { return active_; }
  void reset();

 private:
  uint8_t data_[kMaxSysexBytes] = {};
  int length_ = 0;
  bool active_ = false;
  bool overflow_ = false;
};

// Writes USB-MIDI packets for one complete SysEx message (`data` is F0 ... F7) into
// `out`, which holds `maxPackets` packets of 4 bytes each. Returns the number written,
// or -1 if it doesn't fit.
int encodeUsbSysex(const uint8_t* data, int length, uint8_t* out, int maxPackets);

}  // namespace midi
