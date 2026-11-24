#pragma once
// A frozen copy of sistra::Voice as it was before its render loop was made faster. The
// tests play the same notes through both and check they sound the same, so the faster
// one can't change the sound. Don't edit this to follow the real one.
#include <cmath>
#include <cstdint>

#include "sistra/voice.h"

namespace sistra_ref {

using namespace sistra;

class ReferenceVoice {
 public:
  // About 2ms: long enough not to click, short enough to keep a hi-hat tight.
  static constexpr int kFadeFrames = 64;

  void start(const VoiceParams& params, int track, uint8_t note, uint32_t order, int offset);
  void release(int offset);
  // Ends the voice quickly without a click, for a choke, a retrigger or stealing.
  void fade(int offset);
  void kill() { state_ = State::Idle; }

  bool active() const { return state_ != State::Idle; }
  bool fading() const { return fading_ || fadeDelay_ >= 0; }
  bool releasing() const { return state_ == State::Release || fading_; }
  int track() const { return track_; }
  uint8_t note() const { return note_; }
  uint32_t order() const { return order_; }
  // Where playback is, 0..1 of the sample, for the screens.
  float position() const;
  // Changes the cutoff of a sounding note, for live tweaks.
  void setCutoff(float hz, float resonance);

  // Adds one block into the three buses. `gain0` to `gain1` is the track's mixer level
  // across the block.
  void render(float* dry, float* delay, float* reverb, float gain0, float gain1);

 private:
  enum class State : uint8_t { Idle, Waiting, Attack, Decay, Sustain, Release };
  void updateFilter();
  float nextEnvelope();

  VoiceParams p_;
  State state_ = State::Idle;
  int track_ = -1;
  uint8_t note_ = 0;
  uint32_t order_ = 0;
  int startDelay_ = 0;
  int releaseDelay_ = -1;
  int fadeDelay_ = -1;
  bool fading_ = false;
  int fadeLeft_ = 0;

  // Playback in the sample, 32.32 frames from the region's start, counted forwards in
  // the direction of play.
  uint32_t first_ = 0;  // first frame of the region
  uint32_t length_ = 0;  // frames in the region
  uint32_t loopFrom_ = 0;  // where the loop starts, from the region's start
  uint64_t pos_ = 0;
  uint64_t step_ = 0;
  bool backwards_ = false;  // ping-pong's return trip

  float env_ = 0.0f;
  float attackStep_ = 0.0f;
  float decayCoef_ = 0.0f;
  float releaseCoef_ = 0.0f;

  // State-variable filter (Zavalishin's TPT form).
  float g_ = 0.0f, k_ = 2.0f, a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f;
  float ic1_ = 0.0f, ic2_ = 0.0f;
};

namespace ref_detail {

constexpr float kFrameMs = 1000.0f / static_cast<float>(kSampleRate);
constexpr float kSilent = 1e-4f;  // -80dB: the envelope is done
constexpr float kLn1000 = 6.9077553f;
// The last frames before a one-shot's end fade, in case the sample doesn't end at zero.
constexpr uint32_t kTailFrames = 32;
// A note started part-way into a sample ramps in this fast, so it doesn't click.
constexpr float kMinRampFrames = 16.0f;
constexpr float kToFloat = 1.0f / 32768.0f;

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// Per-frame multiplier that takes a level down by 60dB in `ms`.
inline float coefficientFor(float ms) {
  const float frames = ms / kFrameMs;
  if (frames < 1.0f) return 0.0f;
  return std::exp(-kLn1000 / frames);
}

}  // namespace ref_detail

using namespace ref_detail;


inline void ReferenceVoice::start(const VoiceParams& params, int track, uint8_t note,
                                  uint32_t order, int offset) {
  p_ = params;
  if (!p_.sample.data || p_.sample.frames < 2) {
    state_ = State::Idle;
    return;
  }
  track_ = track;
  note_ = note;
  order_ = order;

  const float frames = static_cast<float>(p_.sample.frames);
  float a = clamp01(p_.start) * frames;
  float b = clamp01(p_.end) * frames;
  if (b < a) {
    const float t = a;
    a = b;
    b = t;
  }
  first_ = static_cast<uint32_t>(a);
  uint32_t last = static_cast<uint32_t>(b);
  if (last > p_.sample.frames) last = p_.sample.frames;
  if (last < first_ + 2) {
    if (first_ + 2 <= p_.sample.frames) {
      last = first_ + 2;
    } else {
      first_ = p_.sample.frames - 2;
      last = p_.sample.frames;
    }
  }
  length_ = last - first_;
  // A loop shorter than the fade would buzz, so it's kept at least that long.
  loopFrom_ = static_cast<uint32_t>(clamp01(p_.loop) * static_cast<float>(length_));
  if (length_ <= 2 * kFadeFrames) {
    loopFrom_ = 0;
  } else if (loopFrom_ > length_ - kFadeFrames) {
    loopFrom_ = length_ - kFadeFrames;
  }
  // A looping sound always follows its gate, or it would never end.
  if (p_.loopMode != LoopMode::Off) p_.oneShot = false;

  const float speed = p_.pitch * static_cast<float>(p_.sample.rate) /
                      static_cast<float>(kSampleRate);
  step_ = static_cast<uint64_t>(speed * 4294967296.0f);
  if (step_ == 0) step_ = 1;
  pos_ = 0;
  backwards_ = false;

  float attackFrames = p_.attackMs / kFrameMs;
  if (attackFrames < kMinRampFrames && (first_ > 0 || p_.reverse)) attackFrames = kMinRampFrames;
  if (attackFrames >= 1.0f) {
    env_ = 0.0f;
    attackStep_ = 1.0f / attackFrames;
    state_ = State::Attack;
  } else {
    env_ = 1.0f;
    state_ = p_.decayMs > 0.0f ? State::Decay : State::Sustain;
  }
  if (p_.decayMs <= 0.0f) p_.sustain = 1.0f;
  p_.sustain = clamp01(p_.sustain);
  decayCoef_ = coefficientFor(p_.decayMs);
  releaseCoef_ = coefficientFor(p_.releaseMs < 1.0f ? 1.0f : p_.releaseMs);

  startDelay_ = offset > 0 ? offset : 0;
  releaseDelay_ = -1;
  fadeDelay_ = -1;
  fading_ = false;
  fadeLeft_ = 0;
  ic1_ = ic2_ = 0.0f;
  updateFilter();
}

inline void ReferenceVoice::release(int offset) {
  if (state_ == State::Idle || p_.oneShot) return;
  releaseDelay_ = offset > 0 ? offset : 0;
}

inline void ReferenceVoice::fade(int offset) {
  if (state_ == State::Idle || fading()) return;
  // Not yet started at all: it can simply go.
  if (startDelay_ > 0 && offset <= 0) {
    state_ = State::Idle;
    return;
  }
  fadeDelay_ = offset > 0 ? offset : 0;
}

inline float ReferenceVoice::position() const {
  if (state_ == State::Idle || p_.sample.frames == 0) return 0.0f;
  const uint32_t i = static_cast<uint32_t>(pos_ >> 32);
  const uint32_t frame = p_.reverse ? first_ + length_ - 1 - (i < length_ ? i : length_ - 1)
                                    : first_ + i;
  return static_cast<float>(frame) / static_cast<float>(p_.sample.frames);
}

inline void ReferenceVoice::setCutoff(float hz, float resonance) {
  p_.cutoffHz = hz;
  p_.resonance = resonance;
  updateFilter();
}

inline void ReferenceVoice::updateFilter() {
  if (p_.filter == FilterType::Off) return;
  float fc = p_.cutoffHz;
  const float top = 0.45f * static_cast<float>(kSampleRate);
  if (fc < 20.0f) fc = 20.0f;
  if (fc > top) fc = top;
  g_ = std::tan(3.14159265f * fc / static_cast<float>(kSampleRate));
  k_ = 2.0f - 1.94f * clamp01(p_.resonance);
  a1_ = 1.0f / (1.0f + g_ * (g_ + k_));
  a2_ = g_ * a1_;
  a3_ = g_ * a2_;
}

inline float ReferenceVoice::nextEnvelope() {
  switch (state_) {
    case State::Attack:
      env_ += attackStep_;
      if (env_ >= 1.0f) {
        env_ = 1.0f;
        state_ = p_.decayMs > 0.0f ? State::Decay : State::Sustain;
      }
      break;
    case State::Decay:
      env_ = p_.sustain + (env_ - p_.sustain) * decayCoef_;
      if (env_ - p_.sustain < kSilent) {
        env_ = p_.sustain;
        state_ = State::Sustain;
      }
      break;
    case State::Release:
      env_ *= releaseCoef_;
      break;
    default:
      break;
  }
  return env_;
}

inline void ReferenceVoice::render(float* dry, float* delay, float* reverb, float gain0,
                                   float gain1) {
  if (state_ == State::Idle) return;
  const int16_t* d = p_.sample.data;
  const uint32_t lastIndex = length_ - 1;
  const float gainStep = (gain1 - gain0) * (1.0f / static_cast<float>(kBlockFrames));
  const bool filtered = p_.filter != FilterType::Off;
  for (int n = 0; n < kBlockFrames; ++n) {
    if (startDelay_ > 0) {
      --startDelay_;
      continue;
    }
    if (releaseDelay_ == 0) {
      releaseDelay_ = -1;
      if (state_ != State::Idle) state_ = State::Release;
    } else if (releaseDelay_ > 0) {
      --releaseDelay_;
    }
    if (fadeDelay_ == 0) {
      fadeDelay_ = -1;
      fading_ = true;
      fadeLeft_ = kFadeFrames;
    } else if (fadeDelay_ > 0) {
      --fadeDelay_;
    }

    // Between frame i0 and the next, whichever way it's moving.
    const uint32_t i0 = static_cast<uint32_t>(pos_ >> 32);
    const uint32_t i1 = i0 < lastIndex ? i0 + 1 : lastIndex;
    const float frac = static_cast<float>(static_cast<uint32_t>(pos_)) * (1.0f / 4294967296.0f);
    const uint32_t f0 = p_.reverse ? first_ + lastIndex - i0 : first_ + i0;
    const uint32_t f1 = p_.reverse ? first_ + lastIndex - i1 : first_ + i1;
    const float s0 = static_cast<float>(d[f0]);
    const float s1 = static_cast<float>(d[f1]);
    float x = (s0 + (s1 - s0) * frac) * kToFloat;

    float amp = nextEnvelope() * p_.gain * (gain0 + gainStep * static_cast<float>(n));
    if (fading_) {
      amp *= static_cast<float>(fadeLeft_) * (1.0f / static_cast<float>(kFadeFrames));
      if (--fadeLeft_ <= 0) {
        state_ = State::Idle;
        return;
      }
    }
    if (p_.loopMode == LoopMode::Off && !backwards_) {
      const uint32_t left = lastIndex - i0;
      if (left < kTailFrames) amp *= static_cast<float>(left) * (1.0f / kTailFrames);
    }

    if (filtered) {
      const float v3 = x - ic2_;
      const float v1 = a1_ * ic1_ + a2_ * v3;
      const float v2 = ic2_ + a2_ * ic1_ + a3_ * v3;
      ic1_ = 2.0f * v1 - ic1_;
      ic2_ = 2.0f * v2 - ic2_;
      switch (p_.filter) {
        case FilterType::LowPass: x = v2; break;
        case FilterType::HighPass: x = x - k_ * v1 - v2; break;
        default: x = v1; break;
      }
    }

    const float y = x * amp;
    dry[n] += y;
    if (p_.delaySend > 0.0f) delay[n] += y * p_.delaySend;
    if (p_.reverbSend > 0.0f) reverb[n] += y * p_.reverbSend;

    // On to the next frame.
    if (!backwards_) {
      pos_ += step_;
    } else {
      pos_ = pos_ > step_ ? pos_ - step_ : 0;
    }
    const uint64_t end = static_cast<uint64_t>(lastIndex) << 32;
    switch (p_.loopMode) {
      case LoopMode::Off:
        if (pos_ >= end) {
          state_ = State::Idle;
          return;
        }
        break;
      case LoopMode::Forward:
        if (pos_ >= end) {
          const uint64_t span = static_cast<uint64_t>(lastIndex - loopFrom_) << 32;
          pos_ = span > 0 ? (pos_ - end) % span + (static_cast<uint64_t>(loopFrom_) << 32)
                          : static_cast<uint64_t>(loopFrom_) << 32;
        }
        break;
      case LoopMode::PingPong: {
        const uint64_t from = static_cast<uint64_t>(loopFrom_) << 32;
        if (!backwards_ && pos_ >= end) {
          const uint64_t over = pos_ - end;
          pos_ = end > over ? end - over : from;
          if (pos_ < from) pos_ = from;
          backwards_ = true;
        } else if (backwards_ && pos_ <= from) {
          const uint64_t under = from - pos_;
          pos_ = from + under;
          if (pos_ > end) pos_ = end;
          backwards_ = false;
        }
        break;
      }
      default:
        break;
    }

    if ((state_ == State::Release || (state_ == State::Sustain && p_.sustain <= 0.0f)) &&
        env_ < kSilent) {
      state_ = State::Idle;
      return;
    }
  }
}

}  // namespace sistra_ref
