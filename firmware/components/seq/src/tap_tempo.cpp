#include "seq/tap_tempo.h"

#include <algorithm>

namespace seq {

uint32_t TapTempo::tap(uint64_t nowMicros, uint32_t current) {
  if (count_ > 0 && nowMicros - lastMicros_ <= kTimeoutMicros) {
    const uint32_t interval = static_cast<uint32_t>(nowMicros - lastMicros_);
    intervals_[0] = intervals_[1];
    intervals_[1] = intervals_[2];
    intervals_[2] = interval;
    if (count_ < 4) ++count_;
  } else {
    count_ = 1;
  }
  lastMicros_ = nowMicros;
  if (count_ < 2) return current;

  const int used = count_ - 1;
  uint64_t total = 0;
  for (int i = 0; i < used; ++i) total += intervals_[2 - i];
  const uint64_t average = total / static_cast<uint64_t>(used);
  // 60e6 microseconds a minute, times 100 for hundredths.
  const uint64_t bpm = 6000000000ull / average;
  return static_cast<uint32_t>(std::clamp<uint64_t>(bpm, kMinBpmHundredths, kMaxBpmHundredths));
}

}  // namespace seq
