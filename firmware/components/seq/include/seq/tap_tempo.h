#pragma once
#include <cstdint>

namespace seq {

// Tempo from taps: the average of the last three intervals, starting again after a pause
// of two seconds. Shared by Bay Mud's sequencer and Sistra Cardputer.
class TapTempo {
 public:
  static constexpr uint32_t kMinBpmHundredths = 2000;
  static constexpr uint32_t kMaxBpmHundredths = 30000;
  static constexpr uint64_t kTimeoutMicros = 2000000;

  // Returns the tapped tempo in hundredths of a BPM, or `current` until there are two taps.
  uint32_t tap(uint64_t nowMicros, uint32_t current);

 private:
  uint64_t lastMicros_ = 0;
  uint32_t intervals_[3] = {};
  int count_ = 0;
};

}  // namespace seq
