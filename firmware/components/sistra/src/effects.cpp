#include "sistra/effects.h"

#include <cmath>
#include <cstring>

namespace sistra {
namespace {

constexpr int kCombBase[Reverb::kCombs] = {810, 862, 927, 984};
constexpr int kAllpassBase[Reverb::kAllpasses] = {403, 163};
constexpr float kToFloat = 1.0f / 32768.0f;

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

}  // namespace

void Delay::clear() {
  std::memset(line_, 0, sizeof(line_));
  lowpass_ = 0.0f;
}

void Delay::set(float frames, float feedback, float tone) {
  target_ = clampf(frames, 32.0f, static_cast<float>(kCapacity - 2));
  feedback_ = clampf(feedback, 0.0f, 0.95f);
  // Tone 1 lets repeats through bright; 0 darkens each one a lot.
  damp_ = 0.08f + 0.9f * clampf(tone, 0.0f, 1.0f);
}

void Delay::process(const float* in, float* out) {
  for (int n = 0; n < kBlockFrames; ++n) {
    frames_ += (target_ - frames_) * 0.0004f;
    float read = static_cast<float>(write_) - frames_;
    if (read < 0.0f) read += static_cast<float>(kCapacity);
    int i0 = static_cast<int>(read);
    const float frac = read - static_cast<float>(i0);
    if (i0 >= kCapacity) i0 -= kCapacity;
    const int i1 = i0 + 1 == kCapacity ? 0 : i0 + 1;
    const float a = static_cast<float>(line_[i0]) * kToFloat;
    const float b = static_cast<float>(line_[i1]) * kToFloat;
    const float echo = a + (b - a) * frac;
    lowpass_ += (echo - lowpass_) * damp_;
    float v = in[n] + lowpass_ * feedback_;
    v = clampf(v, -1.0f, 1.0f);
    line_[write_] = static_cast<int16_t>(v * 32767.0f);
    if (++write_ == kCapacity) write_ = 0;
    out[n] = echo;
  }
}

void Reverb::clear() {
  std::memset(comb_, 0, sizeof(comb_));
  std::memset(allpass_, 0, sizeof(allpass_));
  std::memset(combFilter_, 0, sizeof(combFilter_));
}

void Reverb::set(float size, float decay, float damp) {
  size = clampf(size, 0.0f, 1.0f);
  if (size != size_) {
    size_ = size;
    // From half to one and a half times Freeverb's room.
    const float scale = 0.5f + size;
    for (int i = 0; i < kCombs; ++i) {
      int len = static_cast<int>(static_cast<float>(kCombBase[i]) * scale);
      if (len > kCombCapacity) len = kCombCapacity;
      combLength_[i] = len;
      if (combIndex_[i] >= len) combIndex_[i] = 0;
    }
    for (int i = 0; i < kAllpasses; ++i) {
      int len = static_cast<int>(static_cast<float>(kAllpassBase[i]) * scale);
      if (len > kAllpassCapacity) len = kAllpassCapacity;
      allpassLength_[i] = len;
      if (allpassIndex_[i] >= len) allpassIndex_[i] = 0;
    }
  }
  decay_ = 0.5f + 0.48f * clampf(decay, 0.0f, 1.0f);
  damp_ = 0.95f - 0.85f * clampf(damp, 0.0f, 1.0f);
}

void Reverb::process(const float* in, float* out) {
  for (int n = 0; n < kBlockFrames; ++n) {
    const float input = in[n] * 0.2f;
    float wet = 0.0f;
    for (int c = 0; c < kCombs; ++c) {
      float& slot = comb_[c][combIndex_[c]];
      const float y = slot;
      combFilter_[c] += (y - combFilter_[c]) * damp_;
      slot = input + combFilter_[c] * decay_ + 1e-15f;
      if (++combIndex_[c] >= combLength_[c]) combIndex_[c] = 0;
      wet += y;
    }
    for (int a = 0; a < kAllpasses; ++a) {
      float& slot = allpass_[a][allpassIndex_[a]];
      const float buffered = slot;
      slot = wet + buffered * 0.5f;
      wet = buffered - wet;
      if (++allpassIndex_[a] >= allpassLength_[a]) allpassIndex_[a] = 0;
    }
    out[n] = wet;
  }
}

}  // namespace sistra
