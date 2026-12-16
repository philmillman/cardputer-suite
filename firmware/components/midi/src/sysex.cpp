#include "midi/sysex.h"

namespace midi {

void SysexAssembler::reset() {
  length_ = 0;
  active_ = false;
  overflow_ = false;
}

SysexFeed SysexAssembler::feed(const uint8_t packet[4]) {
  const uint8_t cin = packet[0] & 0x0F;

  int count = 0;
  if (cin == 0x04) {
    // SysEx start or continuation. A new 0xF0 while one is open means the first
    // message was cut short.
    if (active_ && packet[1] == 0xF0) reset();
    if (!active_) {
      if (packet[1] != 0xF0) return SysexFeed::Ignored;
      reset();
      active_ = true;
    }
    count = 3;
  } else if (cin == 0x05 || cin == 0x06 || cin == 0x07) {
    // The last one, two or three bytes of the message. A short message can arrive
    // whole in one of these, with no CIN 4 packet before it.
    count = cin == 0x05 ? 1 : (cin == 0x06 ? 2 : 3);
    if (!active_) {
      if (packet[1] != 0xF0) return SysexFeed::Ignored;  // system common, not SysEx
      reset();
      active_ = true;
    }
  } else {
    if (active_) reset();
    return SysexFeed::Ignored;
  }

  bool complete = false;
  for (int i = 0; i < count; ++i) {
    const uint8_t byte = packet[1 + i];
    if (length_ < kMaxSysexBytes) {
      data_[length_++] = byte;
    } else {
      overflow_ = true;
    }
    if (byte == 0xF7) {
      complete = true;
      break;
    }
  }

  if (complete) {
    active_ = false;
    if (overflow_) {
      reset();
      return SysexFeed::Ignored;
    }
    return SysexFeed::Complete;
  }
  if (overflow_) reset();
  return SysexFeed::Partial;
}

int encodeUsbSysex(const uint8_t* data, int length, uint8_t* out, int maxPackets) {
  if (!data || !out || length <= 0 || maxPackets <= 0) return -1;
  const int packets = (length + 2) / 3;
  if (packets > maxPackets) return -1;

  for (int p = 0; p < packets; ++p) {
    const int offset = p * 3;
    const int remaining = length - offset;
    const int count = remaining < 3 ? remaining : 3;
    uint8_t* packet = out + p * 4;
    packet[0] = remaining > 3 ? 0x04 : (count == 3 ? 0x07 : (count == 2 ? 0x06 : 0x05));
    packet[1] = data[offset];
    packet[2] = count >= 2 ? data[offset + 1] : 0;
    packet[3] = count >= 3 ? data[offset + 2] : 0;
  }
  return packets;
}

}  // namespace midi
