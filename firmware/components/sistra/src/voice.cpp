#include "sistra/voice.h"

#include <cmath>
#include <cstdlib>

#include "sistra/adpcm.h"

namespace sistra {
namespace {

constexpr float kFrameMs = 1000.0f / static_cast<float>(kSampleRate);
constexpr float kSilent = 1e-4f;  // -80dB: the envelope is done
constexpr float kLn1000 = 6.9077553f;
// The last frames before a one-shot's end fade, in case the sample doesn't end at zero.
constexpr uint32_t kTailFrames = 32;
// A note started part-way into a sample ramps in this fast, so it doesn't click.
constexpr float kMinRampFrames = 16.0f;
constexpr float kToFloat = 1.0f / 32768.0f;

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// Per-frame multiplier that takes a level down by 60dB in `ms`.
float coefficientFor(float ms) {
  const float frames = ms / kFrameMs;
  if (frames < 1.0f) return 0.0f;
  return std::exp(-kLn1000 / frames);
}

}  // namespace

void Voice::start(const VoiceParams& params, int track, uint8_t note, uint32_t order,
                  int offset) {
  p_ = params;
  if (!p_.sample.loaded() || p_.sample.frames < 2) {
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
  windowFrom_ = kNoWindow;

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

  baseStep_ = step_;
  modGainFrom_ = modGainTo_ = 1.0f;
  if (p_.mod.active()) {
    rng_ = rng_ * 1664525u + 1013904223u + order;
    if (rng_ == 0) rng_ = 1;
    lfo_.restart(rng_);
    fenv_ = 1.0f;
    // The filter envelope falls by 60dB over its decay, a block at a time.
    const float blocks = static_cast<float>(p_.mod.fenvDecayMs) /
                         (kFrameMs * static_cast<float>(kBlockFrames));
    fenvCoef_ = blocks < 1.0f ? 0.0f : std::exp(-kLn1000 / blocks);
  }
}

void Voice::modulate(float trackLfo, float tiltX, float tiltY) {
  if (state_ == State::Idle) return;
  const VoiceMod& m = p_.mod;
  float lfo = trackLfo;
  if (m.trigger == LfoTrigger::Hit) {
    lfo = lfo_.value(m.shape);
    lfo_.advance(m.lfoHz() * (static_cast<float>(kBlockFrames) / static_cast<float>(kSampleRate)),
                 rng_);
  }
  ModOffsets o;
  o.add(m.lfoTarget, lfo * VoiceMod::depth(m.lfoDepth));
  o.add(m.tiltXTarget, tiltX * VoiceMod::depth(m.tiltXDepth));
  o.add(m.tiltYTarget, tiltY * VoiceMod::depth(m.tiltYDepth));
  o.octaves += m.fenvOctaves() * fenv_;
  fenv_ *= fenvCoef_;

  step_ = o.semis != 0.0f
              ? static_cast<uint64_t>(static_cast<float>(baseStep_) * std::exp2(o.semis / 12.0f))
              : baseStep_;
  if (step_ == 0) step_ = 1;
  if (p_.filter != FilterType::Off) {
    const float hz = p_.cutoffHz * std::exp2(o.octaves);
    // tan() is the filter's cost, so it's only worked out again when the cutoff moved.
    if (std::fabs(hz - filterHz_) > filterHz_ * 0.002f) updateFilterAt(hz);
  }
  modGainFrom_ = modGainTo_;
  const float g = 1.0f + o.level;
  modGainTo_ = g < 0.0f ? 0.0f : (g > 2.0f ? 2.0f : g);
}

void Voice::release(int offset) {
  if (state_ == State::Idle || p_.oneShot) return;
  releaseDelay_ = offset > 0 ? offset : 0;
}

void Voice::fade(int offset) {
  if (state_ == State::Idle || fading()) return;
  // Not yet started at all: it can simply go.
  if (startDelay_ > 0 && offset <= 0) {
    state_ = State::Idle;
    return;
  }
  fadeDelay_ = offset > 0 ? offset : 0;
}

float Voice::position() const {
  if (state_ == State::Idle || p_.sample.frames == 0) return 0.0f;
  const uint32_t i = static_cast<uint32_t>(pos_ >> 32);
  const uint32_t frame = p_.reverse ? first_ + length_ - 1 - (i < length_ ? i : length_ - 1)
                                    : first_ + i;
  return static_cast<float>(frame) / static_cast<float>(p_.sample.frames);
}

void Voice::setCutoff(float hz, float resonance) {
  p_.cutoffHz = hz;
  p_.resonance = resonance;
  updateFilter();
}

void Voice::updateFilterAt(float hz) {
  filterHz_ = hz;
  if (p_.filter == FilterType::Off) return;
  float fc = hz;
  const float top = 0.45f * static_cast<float>(kSampleRate);
  if (fc < 20.0f) fc = 20.0f;
  if (fc > top) fc = top;
  g_ = std::tan(3.14159265f * fc / static_cast<float>(kSampleRate));
  k_ = 2.0f - 1.94f * clamp01(p_.resonance);
  a1_ = 1.0f / (1.0f + g_ * (g_ + k_));
  a2_ = g_ * a1_;
  a3_ = g_ * a2_;
}

struct Voice::Hot {
  // The sample, from the region's first frame in the direction of play: frame i of the
  // region is base[dir * i]. For ADPCM, base is null and the window has the frames.
  const int16_t* base;
  int32_t dir;
  uint32_t lastIndex;
  uint64_t pos;
  uint64_t step;
  uint64_t end;       // lastIndex, in 32.32
  uint64_t loopFrom;  // in 32.32
  uint64_t span;      // of a forward loop, in 32.32
  LoopMode loopMode;
  bool tail;  // a one-shot run to its end, so its last frames fade
  bool backwards;

  State state;
  bool hasDecay;
  float env;
  float attackStep, decayCoef, releaseCoef, sustain;
  float gain;

  bool fading;
  int fadeLeft;

  float ic1, ic2, a1, a2, a3, k;
  float delaySend, reverbSend;
};

// An ADPCM voice's window, for the block. It's kept apart from Hot, which the window's
// functions don't need: Hot never leaves render(), so the compiler can keep it in
// registers, as it can't for anything whose address is passed on.
struct Voice::Window {
  const uint8_t* blocks;
  uint32_t origin;  // the sample frame of the region's frame 0
  int32_t dir;
  uint32_t lastIndex;
  int16_t* data;
  uint32_t from;  // the sample frame of data[0]
  int32_t shift;  // origin - from: region frame i is data[shift + dir * i]
  int decoded;    // data[0..decoded - 1] are decoded
  int valid;      // and so is everything to data[valid], which can be the next block's
  adpcm::Decoder decoder;
};

void Voice::startWindow(Window& w, uint32_t frame) {
  const uint32_t block = frame / adpcm::kBlockFrames;
  w.from = block * adpcm::kBlockFrames;
  w.shift = static_cast<int32_t>(w.origin - w.from);
  w.decoder = adpcm::startBlock(w.blocks + block * adpcm::kBlockBytes);
  w.data[0] = static_cast<int16_t>(w.decoder.predictor);
  w.decoded = 1;
  w.valid = 0;
}

void Voice::decodeWindow(Window& w, uint32_t upTo) {
  const uint8_t* at = w.blocks + w.from / adpcm::kBlockFrames * adpcm::kBlockBytes;
  const int to = upTo < adpcm::kBlockFrames ? static_cast<int>(upTo) + 1 : adpcm::kBlockFrames;
  if (to > w.decoded) {
    adpcm::decodeRange(at, w.decoded, to, w.decoder, w.data);
    w.decoded = to;
  }
  if (w.valid < w.decoded - 1) w.valid = w.decoded - 1;
  // Only asked for when the voice reads between this block's last frame and the next's
  // first, so the next block is there.
  if (upTo == adpcm::kBlockFrames && w.valid < adpcm::kBlockFrames) {
    w.data[adpcm::kBlockFrames] = adpcm::firstFrame(at + adpcm::kBlockBytes);
    w.valid = adpcm::kBlockFrames;
  }
}

int Voice::prepareWindow(Window& w, uint64_t pos, uint64_t step, bool backwards, int want) {
  const uint32_t i0 = static_cast<uint32_t>(pos >> 32);
  const uint32_t i1 = i0 < w.lastIndex ? i0 + 1 : w.lastIndex;
  const uint32_t a = w.origin + static_cast<uint32_t>(w.dir * static_cast<int32_t>(i0));
  const uint32_t b = w.origin + static_cast<uint32_t>(w.dir * static_cast<int32_t>(i1));
  const uint32_t low = a < b ? a : b;
  const uint32_t high = a < b ? b : a;
  if (low - w.from >= static_cast<uint32_t>(adpcm::kBlockFrames)) startWindow(w, low);

  // Decoded as far as this run will read, if it's going up through the sample's frames;
  // going down, everything below is decoded already.
  int64_t need = static_cast<int64_t>(high) - w.from;
  if ((w.dir > 0) != backwards) {
    const uint64_t ahead = static_cast<uint64_t>(want) * step;
    const uint64_t far = backwards ? (pos > ahead ? pos - ahead : 0) : pos + ahead;
    uint64_t farIndex = (far >> 32) + 1;
    if (farIndex > w.lastIndex) farIndex = w.lastIndex;
    const int64_t farOffset = static_cast<int64_t>(w.origin) + w.dir * static_cast<int64_t>(farIndex) -
                              static_cast<int64_t>(w.from);
    if (farOffset > need) need = farOffset;
    if (need > adpcm::kBlockFrames) need = adpcm::kBlockFrames;
  }
  decodeWindow(w, static_cast<uint32_t>(need));

  // The region frames i0 can be at with both its frames inside what's decoded.
  const int64_t top = static_cast<int64_t>(w.from) + w.valid;
  const int64_t lowest = w.dir > 0 ? static_cast<int64_t>(w.from) - w.origin
                                   : static_cast<int64_t>(w.origin) - top;
  const int64_t highest = w.dir > 0 ? top - w.origin : static_cast<int64_t>(w.origin) - w.from;
  const int64_t last = w.lastIndex;
  const int64_t highestI0 = highest >= last ? last : highest - 1;
  uint64_t count;
  if (!backwards) {
    count = ((static_cast<uint64_t>(highestI0 + 1) << 32) - pos - 1) / step + 1;
  } else if (lowest <= 0) {
    count = static_cast<uint64_t>(want);
  } else {
    count = (pos - (static_cast<uint64_t>(lowest) << 32)) / step + 1;
  }
  return count < static_cast<uint64_t>(want) ? static_cast<int>(count) : want;
}

template <FilterType F, bool Adpcm>
bool Voice::renderRun(Hot& h, Window& w, int from, int to, float* dry, float* delay,
                      float* reverb, float gain0, float gainStep) {
  // ADPCM: the frames before this read inside the window, which are window[shift + dir * i].
  int safeTo = from;
  const int16_t* window = nullptr;
  int32_t shift = 0;
  for (int n = from; n < to; ++n) {
    if (Adpcm && n >= safeTo) {
      safeTo = n + prepareWindow(w, h.pos, h.step, h.backwards, to - n);
      window = w.data;
      shift = w.shift;
    }
    // Between frame i0 and the next, whichever way it's moving.
    const uint32_t i0 = static_cast<uint32_t>(h.pos >> 32);
    const uint32_t i1 = i0 < h.lastIndex ? i0 + 1 : h.lastIndex;
    const float frac = static_cast<float>(static_cast<uint32_t>(h.pos)) * (1.0f / 4294967296.0f);
    float s0;
    float s1;
    if (Adpcm) {
      const int32_t at0 = shift + h.dir * static_cast<int32_t>(i0);
      const int32_t at1 = shift + h.dir * static_cast<int32_t>(i1);
#ifdef SISTRA_CHECK_WINDOW
      // The host's tests check that the frame loop only reads what prepareWindow() readied.
      if (at0 < 0 || at0 > w.valid || at1 < 0 || at1 > w.valid) std::abort();
#endif
      s0 = static_cast<float>(window[at0]);
      s1 = static_cast<float>(window[at1]);
    } else {
      s0 = static_cast<float>(h.base[h.dir * static_cast<int32_t>(i0)]);
      s1 = static_cast<float>(h.base[h.dir * static_cast<int32_t>(i1)]);
    }
    float x = (s0 + (s1 - s0) * frac) * kToFloat;
    switch (h.state) {
      case State::Attack:
        h.env += h.attackStep;
        if (h.env >= 1.0f) {
          h.env = 1.0f;
          h.state = h.hasDecay ? State::Decay : State::Sustain;
        }
        break;
      case State::Decay:
        h.env = h.sustain + (h.env - h.sustain) * h.decayCoef;
        if (h.env - h.sustain < kSilent) {
          h.env = h.sustain;
          h.state = State::Sustain;
        }
        break;
      case State::Release:
        h.env *= h.releaseCoef;
        break;
      default:
        break;
    }
    float amp = h.env * h.gain * (gain0 + gainStep * static_cast<float>(n));
    if (h.fading) {
      amp *= static_cast<float>(h.fadeLeft) * (1.0f / static_cast<float>(kFadeFrames));
      if (--h.fadeLeft <= 0) return false;
    }
    if (h.tail) {
      const uint32_t left = h.lastIndex - i0;
      if (left < kTailFrames) amp *= static_cast<float>(left) * (1.0f / kTailFrames);
    }

    if (F != FilterType::Off) {
      const float v3 = x - h.ic2;
      const float v1 = h.a1 * h.ic1 + h.a2 * v3;
      const float v2 = h.ic2 + h.a2 * h.ic1 + h.a3 * v3;
      h.ic1 = 2.0f * v1 - h.ic1;
      h.ic2 = 2.0f * v2 - h.ic2;
      if (F == FilterType::LowPass) {
        x = v2;
      } else if (F == FilterType::HighPass) {
        x = x - h.k * v1 - v2;
      } else {
        x = v1;
      }
    }

    const float y = x * amp;
    dry[n] += y;
    if (h.delaySend > 0.0f) delay[n] += y * h.delaySend;
    if (h.reverbSend > 0.0f) reverb[n] += y * h.reverbSend;

    // On to the next frame.
    if (!h.backwards) {
      h.pos += h.step;
    } else {
      h.pos = h.pos > h.step ? h.pos - h.step : 0;
    }
    switch (h.loopMode) {
      case LoopMode::Off:
        if (h.pos >= h.end) return false;
        break;
      case LoopMode::Forward:
        if (h.pos >= h.end) {
          h.pos = h.span > 0 ? (h.pos - h.end) % h.span + h.loopFrom : h.loopFrom;
          if (Adpcm) safeTo = n + 1;  // somewhere else in the sample now
        }
        break;
      case LoopMode::PingPong:
        if (!h.backwards && h.pos >= h.end) {
          const uint64_t over = h.pos - h.end;
          h.pos = h.end > over ? h.end - over : h.loopFrom;
          if (h.pos < h.loopFrom) h.pos = h.loopFrom;
          h.backwards = true;
          if (Adpcm) safeTo = n + 1;
        } else if (h.backwards && h.pos <= h.loopFrom) {
          const uint64_t under = h.loopFrom - h.pos;
          h.pos = h.loopFrom + under;
          if (h.pos > h.end) h.pos = h.end;
          h.backwards = false;
          if (Adpcm) safeTo = n + 1;
        }
        break;
      default:
        break;
    }

    if ((h.state == State::Release || (h.state == State::Sustain && h.sustain <= 0.0f)) &&
        h.env < kSilent) {
      return false;
    }
  }
  return true;
}

template <bool Adpcm>
void Voice::renderBlock(int n, float* dry, float* delay, float* reverb, float gain0,
                        float gain1) {
  const uint32_t lastIndex = length_ - 1;
  const uint32_t origin = p_.reverse ? first_ + lastIndex : first_;
  Hot h;
  h.base = Adpcm ? nullptr : p_.sample.data + origin;
  h.dir = p_.reverse ? -1 : 1;
  h.lastIndex = lastIndex;
  h.pos = pos_;
  h.step = step_;
  h.end = static_cast<uint64_t>(lastIndex) << 32;
  h.loopFrom = static_cast<uint64_t>(loopFrom_) << 32;
  h.span = static_cast<uint64_t>(lastIndex - loopFrom_) << 32;
  h.loopMode = p_.loopMode;
  // backwards_ is only ever set by ping-pong, so a one-shot never runs backwards.
  h.tail = p_.loopMode == LoopMode::Off;
  h.backwards = backwards_;
  h.state = state_;
  h.hasDecay = p_.decayMs > 0.0f;
  h.env = env_;
  h.attackStep = attackStep_;
  h.decayCoef = decayCoef_;
  h.releaseCoef = releaseCoef_;
  h.sustain = p_.sustain;
  h.gain = p_.gain;
  h.fading = fading_;
  h.fadeLeft = fadeLeft_;
  h.ic1 = ic1_;
  h.ic2 = ic2_;
  h.a1 = a1_;
  h.a2 = a2_;
  h.a3 = a3_;
  h.k = k_;
  h.delaySend = p_.delaySend;
  h.reverbSend = p_.reverbSend;

  Window w;
  if (Adpcm) {
    w.blocks = p_.sample.blocks;
    w.origin = origin;
    w.dir = h.dir;
    w.lastIndex = lastIndex;
    w.data = window_;
    w.from = windowFrom_;
    w.shift = static_cast<int32_t>(origin - windowFrom_);
    w.decoded = decoded_;
    w.valid = valid_;
    w.decoder = adpcm::Decoder{predictor_, stepIndex_};
  }

  const float gainStep = (gain1 - gain0) * (1.0f / static_cast<float>(kBlockFrames));
  bool playing = true;
  while (playing && n < kBlockFrames) {
    // A release or fade due on this frame.
    if (releaseDelay_ == 0) {
      releaseDelay_ = -1;
      h.state = State::Release;
    }
    if (fadeDelay_ == 0) {
      fadeDelay_ = -1;
      h.fading = true;
      h.fadeLeft = kFadeFrames;
    }
    // Run to the next one, or the block's end.
    int to = kBlockFrames;
    if (releaseDelay_ > 0 && n + releaseDelay_ < to) to = n + releaseDelay_;
    if (fadeDelay_ > 0 && n + fadeDelay_ < to) to = n + fadeDelay_;
    if (releaseDelay_ > 0) releaseDelay_ -= to - n;
    if (fadeDelay_ > 0) fadeDelay_ -= to - n;
    switch (p_.filter) {
      case FilterType::LowPass:
        playing = renderRun<FilterType::LowPass, Adpcm>(h, w, n, to, dry, delay, reverb, gain0,
                                                        gainStep);
        break;
      case FilterType::HighPass:
        playing = renderRun<FilterType::HighPass, Adpcm>(h, w, n, to, dry, delay, reverb, gain0,
                                                         gainStep);
        break;
      case FilterType::BandPass:
        playing = renderRun<FilterType::BandPass, Adpcm>(h, w, n, to, dry, delay, reverb, gain0,
                                                         gainStep);
        break;
      default:
        playing = renderRun<FilterType::Off, Adpcm>(h, w, n, to, dry, delay, reverb, gain0,
                                                    gainStep);
        break;
    }
    n = to;
  }

  pos_ = h.pos;
  backwards_ = h.backwards;
  state_ = playing ? h.state : State::Idle;
  env_ = h.env;
  fading_ = h.fading;
  fadeLeft_ = h.fadeLeft;
  ic1_ = h.ic1;
  ic2_ = h.ic2;
  if (Adpcm) {
    windowFrom_ = w.from;
    decoded_ = w.decoded;
    valid_ = w.valid;
    predictor_ = w.decoder.predictor;
    stepIndex_ = w.decoder.index;
  }
}

// Out of line, so the 16-bit loops inlined into render() are compiled as on their own.
__attribute__((noinline)) void Voice::renderAdpcm(int n, float* dry, float* delay, float* reverb,
                                                  float gain0, float gain1) {
  renderBlock<true>(n, dry, delay, reverb, gain0, gain1);
}

void Voice::render(float* dry, float* delay, float* reverb, float gain0, float gain1) {
  if (state_ == State::Idle) return;
  int n = 0;
  // Waiting to start: nothing else counts down until it does.
  if (startDelay_ > 0) {
    n = startDelay_ < kBlockFrames ? startDelay_ : kBlockFrames;
    startDelay_ -= n;
    if (n >= kBlockFrames) return;
  }
  // A modulated level rides on the track's, so a voice without modulation plays as it did.
  if (modGainFrom_ != 1.0f || modGainTo_ != 1.0f) {
    gain0 *= modGainFrom_;
    gain1 *= modGainTo_;
  }
  if (p_.sample.data) {
    renderBlock<false>(n, dry, delay, reverb, gain0, gain1);
  } else {
    renderAdpcm(n, dry, delay, reverb, gain0, gain1);
  }
}

}  // namespace sistra
