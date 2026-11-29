#include "synth/voice.h"

#include <cmath>

#include "synth/dsp_tables.h"

namespace synth {
namespace {

constexpr float kPhaseToUnit = 1.0f / 4294967296.0f;
constexpr float kUnitToPhase = 4294967296.0f;

float coefFor(float seconds, float rate) {
  const float t = seconds < 1e-4f ? 1e-4f : seconds;
  return 1.0f - std::exp(-1.0f / (t * rate));
}

float semisToHz(float semis) {
  return 440.0f * std::pow(2.0f, (semis - 69.0f) / 12.0f);
}

// Band-limiting correction for a saw or square edge. t and dt are in 0..1.
inline float polyBlep(float t, float dt) {
  if (t < dt) {
    const float x = t / dt;
    return x + x - x * x - 1.0f;
  }
  if (t > 1.0f - dt) {
    const float x = (t - 1.0f) / dt;
    return x * x + x + x + 1.0f;
  }
  return 0.0f;
}

inline uint32_t hzToInc(float hz, float sampleRate) {
  float cycles = hz / sampleRate;
  if (cycles > 0.45f) cycles = 0.45f;
  return static_cast<uint32_t>(cycles * kUnitToPhase);
}

}  // namespace

void Envelope::trigger(const Adsr& a, float rate) {
  // Starts from the current level so a retrigger does not click.
  attackCoef_ = coefFor(a.attack, rate);
  decayCoef_ = coefFor(a.decay, rate);
  releaseCoef_ = coefFor(a.release, rate);
  sustain_ = a.sustain;
  stage_ = Stage::Attack;
}

void Envelope::release() {
  if (stage_ != Stage::Idle) stage_ = Stage::Release;
}

void Envelope::silence() {
  stage_ = Stage::Idle;
  level_ = 0.0f;
}

void Svf::set(float cutoffHz, float resonance, float sampleRate) {
  const float maxHz = sampleRate * 0.45f;
  const float hz = cutoffHz < 20.0f ? 20.0f : (cutoffHz > maxHz ? maxHz : cutoffHz);
  const float g = std::tan(kPi * hz / sampleRate);
  const float k = 2.0f - 1.96f * resonance;
  a1_ = 1.0f / (1.0f + g * (g + k));
  a2_ = g * a1_;
  a3_ = g * a2_;
  if (std::fabs(ic1_) < 1e-15f) ic1_ = 0.0f;
  if (std::fabs(ic2_) < 1e-15f) ic2_ = 0.0f;
}

void Voice::prepare(float sampleRate, uint32_t seed) {
  sampleRate_ = sampleRate;
  blockRate_ = sampleRate / kBlockSize;
  rng_ = seed * 2654435761u + 1u;
  initDspTables();
}

uint32_t Voice::nextRandom() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

void Voice::trigger(const Patch& patch, uint8_t channel, uint8_t note, uint8_t velocity,
                    float bendSemis, bool legato, uint32_t age) {
  const bool wasActive = active();
  channel_ = channel;
  note_ = note;
  gate_ = true;
  sustained_ = false;
  age_ = age;
  velocity_ = static_cast<float>(velocity) / 127.0f;
  pitchTarget_ = static_cast<float>(note);
  bendTarget_ = bendSemis;

  if (legato && wasActive) {
    patch_.glideSeconds = patch.glideSeconds;
    glideCoef_ = patch.glideSeconds > 0.0f ? coefFor(patch.glideSeconds, blockRate_) : 1.0f;
    return;
  }

  patch_ = patch;
  velGain_ = 1.0f - patch.velToAmp + patch.velToAmp * velocity_ * velocity_;
  glideCoef_ = patch.glideSeconds > 0.0f ? coefFor(patch.glideSeconds, blockRate_) : 1.0f;
  if (!wasActive) {
    pitch_ = pitchTarget_;
    bend_ = bendSemis;
    filter_.reset();
    gainFrom_ = gainTo_ = 1.0f;
    fmIndexScale_ = 1.0f;
    subMod_ = 0.0f;
    detuneMod_ = 0.0f;
    lfo1RateOctaves_ = 0.0f;
    vibratoPhase_ = static_cast<float>(nextRandom() >> 8) / 16777216.0f;
    // Random oscillator phases stop detuned saws starting in lockstep.
    for (uint32_t& p : phase_) p = nextRandom();
    subPhase_ = 0;
    modPhase_ = 0;
  } else {
    // Re-articulating over a tail: jump the pitch, keep the envelope level.
    pitch_ = pitchTarget_;
  }

  const int oscs = patch.oscCount < 1 ? 1 : (patch.oscCount > 3 ? 3 : patch.oscCount);
  patch_.oscCount = static_cast<uint8_t>(oscs);
  if (mod_) {
    for (int i = 0; i < kModLfos; ++i) {
      if (mod_->lfo[i].trigger == LfoTrigger::Note) noteLfo_[i].restart(rng_);
    }
  }

  const float cents = patch.detuneCents + detuneMod_;
  detuneRatio_[0] = 1.0f;
  detuneRatio_[1] = std::pow(2.0f, cents / 1200.0f);
  detuneRatio_[2] = std::pow(2.0f, -cents / 1200.0f);

  amp_.trigger(patch.amp, sampleRate_);
  filterEnv_.trigger(patch.filterEnv, blockRate_);
  indexEnv_ = 1.0f;
  indexCoef_ = coefFor(patch.fmIndexDecay, sampleRate_);
}

void Voice::updatePatch(const Patch& patch) {
  if (!active() || patch.engine != patch_.engine) return;
  // A new oscillator's phase was never set up, so the count waits for the next note too.
  const uint8_t oscs = patch_.oscCount;
  const Adsr amp = patch_.amp;
  const Adsr filterEnv = patch_.filterEnv;
  patch_ = patch;
  patch_.oscCount = oscs;
  patch_.amp = amp;
  patch_.filterEnv = filterEnv;
  detuneRatio_[1] = std::pow(2.0f, (patch.detuneCents + detuneMod_) / 1200.0f);
  detuneRatio_[2] = std::pow(2.0f, -(patch.detuneCents + detuneMod_) / 1200.0f);
  glideCoef_ = patch.glideSeconds > 0.0f ? coefFor(patch.glideSeconds, blockRate_) : 1.0f;
  indexCoef_ = coefFor(patch.fmIndexDecay, sampleRate_);
}

void Voice::release() {
  gate_ = false;
  sustained_ = false;
  amp_.release();
  filterEnv_.release();
}

void Voice::silence() {
  gate_ = false;
  sustained_ = false;
  amp_.silence();
  filterEnv_.silence();
}

bool Voice::modulate(const ModInputs& in, ModSums& sums) {
  if (!mod_ || !mod_->active()) return false;
  ModSourceValues src;
  for (int i = 0; i < kModLfos; ++i) {
    const ModLfo& lfo = mod_->lfo[i];
    float value = 0.0f;
    if (lfo.trigger == LfoTrigger::Note) {
      value = noteLfo_[i].value(lfo.shape);
      float rate = lfo.rateHz;
      if (i == 0 && lfo1RateOctaves_ != 0.0f) rate *= std::exp2(lfo1RateOctaves_);
      noteLfo_[i].advance(rate / blockRate_, rng_);
    } else if (sharedLfos_) {
      value = sharedLfos_[i];
    }
    src.v[static_cast<int>(ModSource::Lfo1) + i] = value;
  }
  src.v[static_cast<int>(ModSource::TiltX)] = in.tiltX;
  src.v[static_cast<int>(ModSource::TiltY)] = in.tiltY;
  src.v[static_cast<int>(ModSource::Shake)] = in.shake;
  src.v[static_cast<int>(ModSource::Velocity)] = velocity_;
  const float key = (static_cast<float>(note_) - 60.0f) / 24.0f;
  src.v[static_cast<int>(ModSource::Key)] = key < -1.0f ? -1.0f : (key > 1.0f ? 1.0f : key);
  src.v[static_cast<int>(ModSource::ModWheel)] = in.wheel;
  src.v[static_cast<int>(ModSource::Pressure)] = in.pressure[channel_ & 15];
  sumRoutes(*mod_, src, sums);
  lfo1RateOctaves_ = sums[ModTarget::Lfo1Rate] * kModRateOctaves;
  return true;
}

void Voice::updateBlockParams(const ModInputs& inputs) {
  ModSums m;
  const bool modded = modulate(inputs, m);
  gainFrom_ = gainTo_;
  if (modded) {
    const float g = 1.0f + m[ModTarget::Level];
    gainTo_ = g < 0.0f ? 0.0f : (g > 2.0f ? 2.0f : g);
    fmIndexScale_ = std::exp2(m[ModTarget::FmIndex] * kModFmOctaves);
    subMod_ = m[ModTarget::SubLevel];
  } else {
    gainTo_ = 1.0f;
    fmIndexScale_ = 1.0f;
    subMod_ = 0.0f;
  }
  const float detune = m[ModTarget::Detune] * kModDetuneCents;
  if (detune != detuneMod_) {
    detuneMod_ = detune;
    detuneRatio_[1] = std::pow(2.0f, (patch_.detuneCents + detune) / 1200.0f);
    detuneRatio_[2] = std::pow(2.0f, -(patch_.detuneCents + detune) / 1200.0f);
  }

  pitch_ += (pitchTarget_ - pitch_) * glideCoef_;
  // About 8ms of smoothing so TriplePlay's bend steps don't zipper.
  bend_ += (bendTarget_ - bend_) * 0.25f;

  vibratoPhase_ += patch_.vibratoHz / blockRate_;
  if (vibratoPhase_ >= 1.0f) vibratoPhase_ -= 1.0f;
  const float vibCents =
      patch_.vibratoCents + modWheel_ * 40.0f + m[ModTarget::VibratoDepth] * kModVibratoCents;
  const float vib = sineLookup(vibratoPhase_) * vibCents / 100.0f;

  const float hz = semisToHz(pitch_ + bend_ + vib + m[ModTarget::Pitch] * kModPitchSemis);
  switch (patch_.engine) {
    case Engine::Pad:
      for (int i = 0; i < patch_.oscCount; ++i) {
        inc_[i] = hzToInc(hz * detuneRatio_[i], sampleRate_);
      }
      break;
    case Engine::Fm:
      inc_[0] = hzToInc(hz, sampleRate_);
      modInc_ = hzToInc(hz * patch_.fmRatio, sampleRate_);
      break;
    case Engine::Mono:
      inc_[0] = hzToInc(hz, sampleRate_);
      subInc_ = hzToInc(hz * 0.5f, sampleRate_);
      break;
  }

  if (patch_.engine != Engine::Fm) {
    const float fenv = filterEnv_.process();
    const float octaves = fenv * patch_.filterEnvOctaves +
                          patch_.keyTrack * (pitch_ - 60.0f) / 12.0f +
                          velocity_ * patch_.velToCutoffOctaves + brightness_ +
                          m[ModTarget::Cutoff] * kModCutoffOctaves;
    float resonance = patch_.resonance;
    if (modded) {
      resonance += m[ModTarget::Resonance];
      resonance = resonance < 0.0f ? 0.0f : (resonance > 0.98f ? 0.98f : resonance);
    }
    filter_.set(patch_.cutoffHz * std::pow(2.0f, octaves), resonance, sampleRate_);
  }
}

void Voice::renderPad(float* out) {
  const int oscs = patch_.oscCount;
  const float scale = patch_.gain * velGain_ / (oscs == 1 ? 1.0f : (oscs == 2 ? 1.4f : 1.7f));
  float g = gainFrom_;
  const float dg = (gainTo_ - gainFrom_) * (1.0f / kBlockSize);
  for (int n = 0; n < kBlockSize; ++n) {
    float sum = 0.0f;
    for (int i = 0; i < oscs; ++i) {
      const float t = static_cast<float>(phase_[i]) * kPhaseToUnit;
      const float dt = static_cast<float>(inc_[i]) * kPhaseToUnit;
      sum += 2.0f * t - 1.0f - polyBlep(t, dt);
      phase_[i] += inc_[i];
    }
    out[n] += filter_.process(sum) * amp_.process() * (scale * g);
    g += dg;
  }
}

void Voice::renderFm(float* out) {
  const float scale = patch_.gain * velGain_;
  const float sustain = patch_.fmIndexSustain;
  const float peak = patch_.fmIndex * (0.4f + 0.6f * velocity_) * fmIndexScale_;
  float g = gainFrom_;
  const float dg = (gainTo_ - gainFrom_) * (1.0f / kBlockSize);
  for (int n = 0; n < kBlockSize; ++n) {
    indexEnv_ += (sustain - indexEnv_) * indexCoef_;
    const float mod = sineLookup(static_cast<float>(modPhase_) * kPhaseToUnit);
    modPhase_ += modInc_;
    // index is in radians of carrier phase; convert to a fraction of a cycle.
    float t = static_cast<float>(phase_[0]) * kPhaseToUnit +
              mod * indexEnv_ * peak * (1.0f / (2.0f * kPi));
    t -= std::floor(t);
    phase_[0] += inc_[0];
    out[n] += sineLookup(t) * amp_.process() * (scale * g);
    g += dg;
  }
}

void Voice::renderMono(float* out) {
  const float scale = patch_.gain * velGain_;
  float sub = patch_.subLevel + subMod_;
  sub = sub < 0.0f ? 0.0f : (sub > 1.0f ? 1.0f : sub);
  float g = gainFrom_;
  const float dg = (gainTo_ - gainFrom_) * (1.0f / kBlockSize);
  for (int n = 0; n < kBlockSize; ++n) {
    const float t = static_cast<float>(phase_[0]) * kPhaseToUnit;
    const float dt = static_cast<float>(inc_[0]) * kPhaseToUnit;
    float x = 2.0f * t - 1.0f - polyBlep(t, dt);
    phase_[0] += inc_[0];
    if (sub > 0.0f) {
      const float st = static_cast<float>(subPhase_) * kPhaseToUnit;
      const float sdt = static_cast<float>(subInc_) * kPhaseToUnit;
      float square = st < 0.5f ? 1.0f : -1.0f;
      square += polyBlep(st, sdt);
      float shifted = st + 0.5f;
      if (shifted >= 1.0f) shifted -= 1.0f;
      square -= polyBlep(shifted, sdt);
      x += square * sub;
      subPhase_ += subInc_;
    }
    out[n] += filter_.process(x) * amp_.process() * (scale * g);
    g += dg;
  }
}

void Voice::render(float* out, const ModInputs& inputs) {
  if (!active()) return;
  updateBlockParams(inputs);
  switch (patch_.engine) {
    case Engine::Pad:
      renderPad(out);
      break;
    case Engine::Fm:
      renderFm(out);
      break;
    case Engine::Mono:
      renderMono(out);
      break;
  }
}

}  // namespace synth
