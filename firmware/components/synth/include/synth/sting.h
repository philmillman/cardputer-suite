#pragma once
#include <cstdint>

#include "synth/patch.h"

namespace synth {

// The startup sound: a synthesized voice singing "Bay Mud" over two chords, E-flat major
// then C major, with a short reverb tail.
//
// It's a formant synthesizer. A buzz made of the chord, with the sung note on top, goes
// through four resonators tuned like a vocal tract, and their frequencies glide between
// the sounds of each syllable: B, the "ay" diphthong, M, the "u" of "mud", and D. The plosives get a short burst of filtered noise.
//
// About 21KB, nearly all of it reverb delay lines, so it's best created when needed and
// freed after.
class StartupSting {
 public:
  void prepare(float sampleRate);
  // Writes the next kBlockSize samples, in -1..1. Returns false once the tail has died
  // away.
  bool render(float* out);
  // How long it runs, the tail included.
  static constexpr float kSeconds = 1.9f;

 private:
  struct Resonator {
    float a = 1.0f, b = 0.0f, c = 0.0f;
    float y1 = 0.0f, y2 = 0.0f;
    void set(float freq, float bandwidth, float sampleRate);
    float process(float x) {
      const float y = a * x + b * y1 + c * y2;
      y2 = y1;
      y1 = y;
      return y;
    }
  };
  struct Comb {
    static constexpr int kMax = 1100;
    float buffer[kMax] = {};
    int length = 1;
    int index = 0;
    float damp = 0.0f;
    float process(float x, float feedback, float damping);
  };
  struct Allpass {
    static constexpr int kMax = 400;
    float buffer[kMax] = {};
    int length = 1;
    int index = 0;
    float process(float x);
  };

  float noise();

  float sampleRate_ = kDefaultSampleRate;
  uint32_t sample_ = 0;
  float phase_[4] = {};
  float ratios_[4] = {1.0f, 1.0f, 1.0f, 1.0f};  // each chord note against the top one
  float vibratoPhase_ = 0.0f;
  float tilt_ = 0.0f;  // softens the buzz
  uint32_t rng_ = 0x2468ACEu;
  Resonator formant_[4];
  Resonator burst_;
  Comb combs_[4];
  Allpass allpasses_[2];
};

}  // namespace synth
