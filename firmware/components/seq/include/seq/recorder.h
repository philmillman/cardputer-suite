#pragma once
#include <cstdint>

#include "seq/project.h"

namespace seq {

// Writes live notes into a track's steps while the pattern plays. A note goes on the
// nearest step, and its gate comes from how long it was held.
class Recorder {
 public:
  static constexpr int kHeld = 12;
  static constexpr uint8_t kMinGate = 10;
  static constexpr uint8_t kMaxGate = 200;  // over 100 ties into the next step

  // `trackTick` is Sequencer::trackTick() for the track when the note arrived.
  void noteOn(Project& project, uint8_t pattern, uint8_t track, uint32_t trackTick,
              uint8_t note, uint8_t velocity);
  void noteOff(Project& project, uint8_t note, uint32_t trackTick);
  // Forgets held notes, e.g. when recording stops. Their steps keep the gate they had.
  void reset();

  // The step a note at `trackTick` lands on.
  static uint8_t stepFor(const Project& project, uint8_t pattern, uint8_t track,
                         uint32_t trackTick);

 private:
  struct Held {
    bool used = false;
    uint8_t note = 0;
    uint8_t pattern = 0;
    uint8_t track = 0;
    uint8_t step = 0;
    uint32_t startTick = 0;
  };
  Held held_[kHeld];
};

}  // namespace seq
