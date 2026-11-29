#pragma once
#include <cstdint>

#include "synth/mod.h"
#include "synth/patch.h"

namespace synth {

class Envelope {
 public:
  // `rate` is the number of process() calls per second.
  void trigger(const Adsr& a, float rate);
  void release();
  void silence();
  float process() {
    switch (stage_) {
      case Stage::Attack:
        level_ += (1.2f - level_) * attackCoef_;
        if (level_ >= 1.0f) {
          level_ = 1.0f;
          stage_ = Stage::Decay;
        }
        break;
      case Stage::Decay:
        level_ += (sustain_ - level_) * decayCoef_;
        break;
      case Stage::Release:
        level_ -= level_ * releaseCoef_;
        if (level_ < 1e-4f) {
          level_ = 0.0f;
          stage_ = Stage::Idle;
        }
        break;
      case Stage::Idle:
        break;
    }
    return level_;
  }
  bool idle() const { return stage_ == Stage::Idle; }
  bool releasing() const { return stage_ == Stage::Release; }
  float level() const { return level_; }

 private:
  enum class Stage : uint8_t { Idle, Attack, Decay, Release };
  Stage stage_ = Stage::Idle;
  float level_ = 0.0f;
  float sustain_ = 0.0f;
  float attackCoef_ = 1.0f;
  float decayCoef_ = 1.0f;
  float releaseCoef_ = 1.0f;
};

// State-variable filter (trapezoidal integration), lowpass output.
class Svf {
 public:
  void reset() { ic1_ = ic2_ = 0.0f; }
  void set(float cutoffHz, float resonance, float sampleRate);
  float process(float x) {
    const float v3 = x - ic2_;
    const float v1 = a1_ * ic1_ + a2_ * v3;
    const float v2 = ic2_ + a2_ * ic1_ + a3_ * v3;
    ic1_ = 2.0f * v1 - ic1_;
    ic2_ = 2.0f * v2 - ic2_;
    return v2;
  }

 private:
  float a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f;
  float ic1_ = 0.0f, ic2_ = 0.0f;
};

class Voice {
 public:
  void prepare(float sampleRate, uint32_t seed);

  // Which modulation the next trigger() plays: the preset's or its part's, which must
  // outlive the note, and that set's shared LFOs' values (kModLfos of them), which Synth
  // keeps up to date. Null for none.
  void useMod(const ModSettings* mod, const float* sharedLfos) {
    mod_ = mod;
    sharedLfos_ = sharedLfos;
  }

  // legato keeps the envelopes running and glides to the new note.
  void trigger(const Patch& patch, uint8_t channel, uint8_t note, uint8_t velocity,
               float bendSemis, bool legato, uint32_t age);
  void release();
  void silence();
  // Takes a changed patch while the note sounds: filter, detune, FM, glide, sub, vibrato
  // and gain move straight away. Envelope times, and a change of engine, wait for the
  // next note.
  void updatePatch(const Patch& patch);
  void setBend(float semis) { bendTarget_ = semis; }
  void setMod(float wheel, float brightnessOctaves) {
    modWheel_ = wheel;
    brightness_ = brightnessOctaves;
  }

  // Adds kBlockSize samples to `out`.
  void render(float* out, const ModInputs& inputs);

  bool active() const { return !amp_.idle(); }
  bool gateOn() const { return gate_; }
  bool sustained() const { return sustained_; }
  void setSustained(bool s) { sustained_ = s; }
  uint8_t channel() const { return channel_; }
  uint8_t note() const { return note_; }
  uint32_t age() const { return age_; }
  float level() const { return amp_.level(); }
  // Sounding pitch in semitones, including glide and bend but not vibrato.
  float pitchSemis() const { return pitch_ + bend_; }

 private:
  uint32_t nextRandom();
  void updateBlockParams(const ModInputs& inputs);
  // The routes' sums for this block. False, leaving `sums` at 0, when nothing's routed.
  bool modulate(const ModInputs& inputs, ModSums& sums);
  void renderPad(float* out);
  void renderFm(float* out);
  void renderMono(float* out);

  Patch patch_;
  float sampleRate_ = kDefaultSampleRate;
  float blockRate_ = kDefaultSampleRate / kBlockSize;
  Envelope amp_;
  Envelope filterEnv_;
  Svf filter_;

  uint8_t channel_ = 0;
  uint8_t note_ = 0;
  bool gate_ = false;
  bool sustained_ = false;
  uint32_t age_ = 0;
  uint32_t rng_ = 1;

  float velocity_ = 0.0f;
  float velGain_ = 1.0f;
  float pitch_ = 60.0f;
  float pitchTarget_ = 60.0f;
  float glideCoef_ = 1.0f;
  float bend_ = 0.0f;
  float bendTarget_ = 0.0f;
  float modWheel_ = 0.0f;
  float brightness_ = 0.0f;
  float vibratoPhase_ = 0.0f;
  float indexEnv_ = 0.0f;
  float indexCoef_ = 0.0f;

  uint32_t phase_[3] = {0, 0, 0};
  uint32_t inc_[3] = {0, 0, 0};
  float detuneRatio_[3] = {1.0f, 1.0f, 1.0f};
  uint32_t subPhase_ = 0;
  uint32_t subInc_ = 0;
  uint32_t modPhase_ = 0;
  uint32_t modInc_ = 0;

  // Modulation. The gain moves in a straight line across each block, from gainFrom_ to
  // gainTo_, so a moving level doesn't click.
  const ModSettings* mod_ = nullptr;
  const float* sharedLfos_ = nullptr;
  LfoState noteLfo_[kModLfos];
  float lfo1RateOctaves_ = 0.0f;  // last block's, for this block's LFO 1
  float gainFrom_ = 1.0f;
  float gainTo_ = 1.0f;
  float fmIndexScale_ = 1.0f;
  float subMod_ = 0.0f;
  float detuneMod_ = 0.0f;  // cents, as detuneRatio_ was last worked out with
};

}  // namespace synth
