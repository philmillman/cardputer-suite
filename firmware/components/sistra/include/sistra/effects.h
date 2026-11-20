#pragma once
#include <cstdint>

#include "sistra/audio.h"

namespace sistra {

// The send effects. There's no PSRAM, so their buffers are what they cost: the delay keeps
// 16-bit samples to halve its line, and the reverb is Freeverb's four combs and two
// allpasses, the same tunings as Bay Mud's.

class Delay {
 public:
  static constexpr int kCapacity = 24000;  // 0.75s at 32kHz, 48KB

  void clear();
  // `frames` is the delay time; it glides there, like tape, rather than jumping.
  void set(float frames, float feedback, float tone);
  // Writes only the echoes to `out`.
  void process(const float* in, float* out);

 private:
  int16_t line_[kCapacity] = {};
  int write_ = 0;
  float frames_ = 8000.0f;
  float target_ = 8000.0f;
  float feedback_ = 0.4f;
  float damp_ = 0.45f;  // how much of each repeat gets through the tone filter
  float lowpass_ = 0.0f;
};

class Reverb {
 public:
  static constexpr int kCombs = 4;
  static constexpr int kAllpasses = 2;
  static constexpr int kCombCapacity = 1500;
  static constexpr int kAllpassCapacity = 620;

  void clear();
  // `size` 0..1 scales the room, `decay` 0..1 the tail, `damp` 0..1 how dark it gets.
  void set(float size, float decay, float damp);
  // Writes only the reverb to `out`.
  void process(const float* in, float* out);

 private:
  float comb_[kCombs][kCombCapacity] = {};
  float allpass_[kAllpasses][kAllpassCapacity] = {};
  int combLength_[kCombs] = {810, 862, 927, 984};
  int allpassLength_[kAllpasses] = {403, 163};
  int combIndex_[kCombs] = {};
  int allpassIndex_[kAllpasses] = {};
  float combFilter_[kCombs] = {};
  float size_ = -1.0f;
  float decay_ = 0.8f;
  float damp_ = 0.4f;
};

}  // namespace sistra
