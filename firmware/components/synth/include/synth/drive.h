#pragma once
#include <cstdint>

// Saturation and grit for a mono bus: a soft clipper driven up to 24dB, then fewer samples
// and fewer bits. No buffers, so it costs a few floats of RAM. Bay Mud's effects run it
// first; Sistra Cardputer runs it on its whole mix. Inline, so it lands in whichever
// caller's code (Sistra's audio path is in IRAM).
namespace synth {

class Drive {
 public:
  void clear() {
    held_ = 0.0f;
    hold_ = 0.0f;
  }

  // `drive` and `grit` 0..1. With both 0 it leaves the samples alone, so a caller can skip
  // it; with drive 0 the clipper is skipped, and with grit 0 the crusher is.
  void process(float* io, int frames, float drive, float grit) {
    if (drive > 0.0f) {
      const float gain = 1.0f + drive * 15.0f;
      // Brings the level back down: about unity for a full-scale bus at a third of the way,
      // and a quarter at the top, where everything is clipping.
      const float makeup = 1.0f / (1.0f + drive * 3.0f);
      for (int n = 0; n < frames; ++n) io[n] = shape(io[n] * gain) * makeup;
    }
    if (grit > 0.0f) {
      // Holding each sample for up to 24 (down to about 1.3kHz at 32kHz), and from 16 bits
      // down to 4. Squared, so the first half of the range is subtle.
      const float hold = 1.0f + grit * grit * 23.0f;
      const float levels = exp2Int(4 + static_cast<int>((1.0f - grit) * 12.0f));
      const float inverse = 1.0f / levels;
      for (int n = 0; n < frames; ++n) {
        hold_ += 1.0f;
        if (hold_ >= hold) {
          hold_ -= hold;
          const float scaled = io[n] * levels;
          held_ = static_cast<float>(static_cast<int32_t>(scaled + (scaled < 0.0f ? -0.5f : 0.5f))) *
                  inverse;
        }
        io[n] = held_;
      }
    }
  }

  // A rational tanh, which reaches ±1 at ±3. Past ±2.9, where it's within 0.00001 of that
  // and would wobble around it by a rounding, it's held at ±1, so it never folds back.
  static float shape(float x) {
    if (x >= 2.9f) return 1.0f;
    if (x <= -2.9f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
  }

 private:
  static float exp2Int(int bits) { return static_cast<float>(1u << bits); }

  float held_ = 0.0f;  // the crusher's current sample
  float hold_ = 0.0f;  // samples since it was taken
};

}  // namespace synth
