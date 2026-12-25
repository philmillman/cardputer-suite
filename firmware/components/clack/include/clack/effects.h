#pragma once
#include <cstdint>

#include "clack/audio.h"
#include "clack/params.h"
#include "synth/drive.h"

namespace clack {

// A state-variable filter: low, high or band-pass, with resonance.
class Filter {
 public:
  void clear() { a_ = b_ = 0.0f; }
  void set(FilterKind kind, float hz, float resonance);
  FilterKind kind() const { return kind_; }
  void process(float* io);

 private:
  FilterKind kind_ = FilterKind::Off;
  float g1_ = 0.0f;
  float g2_ = 0.0f;
  float g3_ = 0.0f;
  float k_ = 1.0f;
  float a_ = 0.0f;
  float b_ = 0.0f;
};

// A tuned comb: a click going in rings like a plucked string or a struck tube at its note.
class Resonator {
 public:
  // Down to C2 at 32kHz, 1KB.
  static constexpr int kCapacity = 512;
  void clear();
  // `ringing` 0..1 is how long it lasts: about 0.05 to 4 seconds.
  void set(float hz, float ringing);
  // Adds `mix` of the ringing to `io` and takes as much of the dry sound out.
  void process(float* io, float mix);

 private:
  int16_t line_[kCapacity] = {};
  int write_ = 0;
  float delay_ = 100.0f;
  float feedback_ = 0.9f;
  float lowpass_ = 0.0f;
};

enum class Punch : uint8_t { None, Stutter, TapeStop, Reverse, HalfSpeed };

// The held effects, which play the last moments of the mix back in other ways. It keeps
// 0.75 seconds, 48KB.
class PunchIn {
 public:
  static constexpr int kCapacity = 24000;
  void clear();
  // `sliceFrames` is how much stutter repeats, and how often reverse and half speed start
  // again from what's just been played.
  void set(Punch punch, int sliceFrames);
  Punch current() const { return punch_; }
  void process(float* io);

 private:
  float read(float back) const;

  int16_t line_[kCapacity] = {};
  int write_ = 0;
  Punch punch_ = Punch::None;
  Punch playing_ = Punch::None;  // still `punch_` while it fades out
  int slice_ = 4000;
  int nextSlice_ = 4000;
  int at_ = 0;           // frames since it started
  float behind_ = 0.0f;  // how far back the tape is reading
  float speed_ = 1.0f;
  float mix_ = 0.0f;
};

}  // namespace clack
