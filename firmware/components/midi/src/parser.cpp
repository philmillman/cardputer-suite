#include "midi/parser.h"

namespace midi {
namespace {

int dataBytesFor(uint8_t status) {
  switch (status & 0xF0) {
    case kProgramChange:
    case kChannelPressure:
      return 1;
    default:
      return 2;
  }
}

}  // namespace

void StreamParser::reset() {
  status_ = 0;
  d1_ = 0;
  haveD1_ = false;
  inSysex_ = false;
}

bool StreamParser::feed(uint8_t byte, Event& out) {
  if (byte >= 0xF8) {
    // Realtime can land anywhere and must not disturb parser state.
    if (byte == 0xF9 || byte == 0xFD) return false;
    out = Event::realtime(byte);
    return true;
  }
  if (byte >= 0xF0) {
    // System common and sysex cancel running status.
    status_ = 0;
    haveD1_ = false;
    inSysex_ = byte == 0xF0;
    return false;
  }
  if (byte >= 0x80) {
    status_ = byte;
    haveD1_ = false;
    inSysex_ = false;
    return false;
  }
  if (inSysex_ || status_ == 0) return false;

  if (dataBytesFor(status_) == 1) {
    out = {status_, byte, 0};
    return true;
  }
  if (!haveD1_) {
    d1_ = byte;
    haveD1_ = true;
    return false;
  }
  out = {status_, d1_, byte};
  haveD1_ = false;  // status_ stays set for running status
  return true;
}

bool decodeUsbPacket(const uint8_t packet[4], Event& out, uint8_t* cable) {
  if (cable) *cable = packet[0] >> 4;
  const uint8_t cin = packet[0] & 0x0F;
  const uint8_t status = packet[1];
  if (cin >= 0x8 && cin <= 0xE) {
    if (status < 0x80 || status >= 0xF0) return false;
    out = {status, static_cast<uint8_t>(packet[2] & 0x7F),
           static_cast<uint8_t>(packet[3] & 0x7F)};
    return true;
  }
  if (cin == 0xF && status >= 0xF8) {
    out = Event::realtime(status);
    return true;
  }
  return false;
}

bool encodeUsbPacket(const Event& e, uint8_t packet[4], uint8_t cable) {
  if (e.status < 0x80) return false;
  const uint8_t cableBits = static_cast<uint8_t>((cable & 0x0F) << 4);
  if (e.isRealtime()) {
    packet[0] = cableBits | 0xF;
    packet[1] = e.status;
    packet[2] = 0;
    packet[3] = 0;
    return true;
  }
  if (e.status >= 0xF0) return false;
  packet[0] = cableBits | static_cast<uint8_t>(e.status >> 4);
  packet[1] = e.status;
  packet[2] = e.d1;
  packet[3] = e.d2;
  return true;
}

}  // namespace midi
