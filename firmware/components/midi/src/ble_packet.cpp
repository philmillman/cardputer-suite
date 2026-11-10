#include "midi/ble_packet.h"

namespace midi {
namespace {

int dataBytes(const Event& e) {
  if (e.isRealtime()) return 0;
  switch (e.status & 0xF0) {
    case kProgramChange:
    case kChannelPressure:
      return 1;
    default:
      return 2;
  }
}

}  // namespace

int BleMidiDecoder::decode(const uint8_t* data, int length, Callback callback,
                           void* context) {
  // The header has bit 7 set and bit 6 clear.
  if (length < 1 || (data[0] & 0xC0) != 0x80) return 0;
  int events = 0;
  // Every status byte follows a timestamp byte, and data bytes never have bit 7 set, so a
  // byte with bit 7 set is a timestamp unless the byte before it was one.
  bool afterTimestamp = false;
  for (int i = 1; i < length; ++i) {
    const uint8_t byte = data[i];
    if ((byte & 0x80) && !afterTimestamp) {
      afterTimestamp = true;
      continue;
    }
    afterTimestamp = false;
    Event e;
    if (parser_.feed(byte, e)) {
      callback(e, context);
      ++events;
    }
  }
  return events;
}

void BleMidiEncoder::setMaxPacket(int bytes) {
  max_ = bytes < 5 ? 5 : (bytes > kCapacity ? kCapacity : bytes);
}

bool BleMidiEncoder::add(const Event& e, uint32_t timeMs) {
  if (e.status < 0x80 || (e.status >= 0xF0 && !e.isRealtime())) return true;
  const auto high = static_cast<uint8_t>((timeMs >> 7) & 0x3F);
  const auto low = static_cast<uint8_t>(0x80 | (timeMs & 0x7F));
  const int need = 2 + dataBytes(e);
  if (size_ == 0) {
    buffer_[0] = static_cast<uint8_t>(0x80 | high);
    headerHigh_ = high;
    size_ = 1;
  } else if (high != headerHigh_ || size_ + need > max_) {
    return false;
  }
  buffer_[size_++] = low;
  buffer_[size_++] = e.status;
  if (need > 2) buffer_[size_++] = e.d1 & 0x7F;
  if (need > 3) buffer_[size_++] = e.d2 & 0x7F;
  return true;
}

}  // namespace midi
