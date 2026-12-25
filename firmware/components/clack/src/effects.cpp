#include "clack/effects.h"

#include <cmath>
#include <cstring>

namespace clack {
namespace {

constexpr float kToFloat = 1.0f / 32768.0f;
constexpr float kRate = static_cast<float>(kSampleRate);
constexpr float kPi = 3.14159265f;

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

}  // namespace

void Filter::set(FilterKind kind, float hz, float resonance) {
  if (kind != kind_) clear();
  kind_ = kind;
  if (kind == FilterKind::Off) return;
  const float g = std::tan(kPi * clampf(hz, 20.0f, 14500.0f) / kRate);
  k_ = 1.0f / (0.6f + 9.4f * resonance * resonance);
  g1_ = 1.0f / (1.0f + g * (g + k_));
  g2_ = g * g1_;
  g3_ = g * g2_;
}

void Filter::process(float* io) {
  if (kind_ == FilterKind::Off) return;
  float a = a_;
  float b = b_;
  const float g1 = g1_, g2 = g2_, g3 = g3_, k = k_;
  const FilterKind kind = kind_;
  for (int n = 0; n < kBlockFrames; ++n) {
    const float in = io[n] + 1e-15f;
    const float v3 = in - b;
    const float band = g1 * a + g2 * v3;
    const float low = b + g2 * a + g3 * v3;
    a = 2.0f * band - a;
    b = 2.0f * low - b;
    if (kind == FilterKind::Low) {
      io[n] = low;
    } else if (kind == FilterKind::High) {
      io[n] = in - k * band - low;
    } else {
      io[n] = band * k;
    }
  }
  a_ = a;
  b_ = b;
}

void Resonator::clear() {
  std::memset(line_, 0, sizeof(line_));
  lowpass_ = 0.0f;
}

void Resonator::set(float hz, float ringing) {
  // The filter in the loop holds it back by about half a frame, which the tuning allows for.
  delay_ = clampf(kRate / clampf(hz, 20.0f, 8000.0f) - 0.43f, 2.0f, static_cast<float>(kCapacity - 2));
  const float seconds = 0.05f * std::exp2f(clampf(ringing, 0.0f, 1.0f) * 6.3f);
  // To -60dB in that long.
  feedback_ = std::exp2f(-9.966f * (delay_ / kRate) / seconds);
}

void Resonator::process(float* io, float mix) {
  const int whole = static_cast<int>(delay_);
  const float frac = delay_ - static_cast<float>(whole);
  const float dry = 1.0f - 0.7f * mix;
  const float wet = 1.4f * mix;
  float low = lowpass_;
  int write = write_;
  for (int n = 0; n < kBlockFrames; ++n) {
    const float a = static_cast<float>(line_[(write - whole) & (kCapacity - 1)]);
    const float b = static_cast<float>(line_[(write - whole - 1) & (kCapacity - 1)]);
    const float y = (a + (b - a) * frac) * kToFloat;
    low += (y - low) * 0.7f;
    const float v = clampf(io[n] * 0.7f + low * feedback_, -1.0f, 1.0f);
    // Rounded towards zero, so a tail dies away instead of sitting at one bit.
    line_[write] = static_cast<int16_t>(v * 32767.0f);
    write = (write + 1) & (kCapacity - 1);
    io[n] = io[n] * dry + y * wet;
  }
  lowpass_ = low;
  write_ = write;
}

void PunchIn::clear() {
  std::memset(line_, 0, sizeof(line_));
  punch_ = playing_ = Punch::None;
  mix_ = 0.0f;
}

void PunchIn::set(Punch punch, int sliceFrames) {
  // Reverse and half speed read up to two slices back while the line fills behind them.
  const int most = kCapacity / 2 - 2 * kBlockFrames;
  nextSlice_ = sliceFrames < 256 ? 256 : (sliceFrames > most ? most : sliceFrames);
  if (punch == punch_) return;
  punch_ = punch;
  if (punch == Punch::None) return;
  playing_ = punch;
  slice_ = nextSlice_;
  at_ = 0;
  behind_ = 0.0f;
  speed_ = 1.0f;
}

float PunchIn::read(float back) const {
  const int whole = static_cast<int>(back);
  const float frac = back - static_cast<float>(whole);
  int i = write_ - whole;
  if (i < 0) i += kCapacity;
  const int j = i == 0 ? kCapacity - 1 : i - 1;
  const float a = static_cast<float>(line_[i]);
  const float b = static_cast<float>(line_[j]);
  return (a + (b - a) * frac) * kToFloat;
}

void PunchIn::process(float* io) {
  constexpr int kEdge = 64;
  constexpr float kFade = 1.0f / 64.0f;
  for (int n = 0; n < kBlockFrames; ++n) {
    const float in = io[n];
    if (++write_ == kCapacity) write_ = 0;
    line_[write_] = static_cast<int16_t>(clampf(in, -1.0f, 1.0f) * 32767.0f);
    if (playing_ == Punch::None) continue;

    mix_ = punch_ == Punch::None ? mix_ - kFade : mix_ + kFade;
    if (mix_ <= 0.0f) {
      mix_ = 0.0f;
      playing_ = Punch::None;
      continue;
    }
    if (mix_ > 1.0f) mix_ = 1.0f;

    float wet = 0.0f;
    if (playing_ == Punch::TapeStop) {
      // Slows to a halt over about 0.6 seconds, so it never falls more than half that behind.
      speed_ -= 1.0f / (0.6f * kRate);
      if (speed_ > 0.0f) {
        behind_ += 1.0f - speed_;
        wet = read(behind_) * (speed_ > 0.1f ? 1.0f : speed_ * 10.0f);
      }
    } else {
      const int t = at_ % slice_;
      const float into = static_cast<float>(t);
      if (playing_ == Punch::Stutter) {
        // The slice just before the key went down, over and over. It's always the same place
        // in the line, which would be written over after 0.75s, so what plays goes back in.
        wet = read(static_cast<float>(slice_));
      } else if (playing_ == Punch::Reverse) {
        wet = read(into * 2.0f);
      } else {
        // The last half slice, stretched over a whole one.
        wet = read(static_cast<float>(slice_) * 0.5f + into * 0.5f);
      }
      // Each slice fades in and out, so the joins don't click.
      const int left = slice_ - 1 - t;
      const int edge = t < left ? t : left;
      const float gain = edge < kEdge ? static_cast<float>(edge) * kFade : 1.0f;
      if (playing_ == Punch::Stutter) {
        line_[write_] = static_cast<int16_t>(clampf(wet, -1.0f, 1.0f) * 32767.0f);
      }
      wet *= gain;
      ++at_;
    }
    io[n] = in + (wet - in) * mix_;
  }
}

}  // namespace clack
