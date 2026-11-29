#include "synth/effects.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "synth/dsp_tables.h"

namespace synth {
namespace {

// Comb and allpass lengths at 32kHz, from the classic Freeverb tunings.
constexpr int kCombBase[Effects::kCombs] = {810, 862, 927, 984};
constexpr int kAllpassBase[Effects::kAllpasses] = {403, 163};

constexpr float kEnsembleRateSlow = 0.6f;
constexpr float kEnsembleRateFast = 5.3f;
constexpr float kEnsembleCentreSec = 0.012f;
constexpr float kEnsembleDepthSlowSec = 0.0035f;
constexpr float kEnsembleDepthFastSec = 0.0006f;

}  // namespace

void Effects::prepare(float sampleRate) {
  sampleRate_ = sampleRate;
  initDspTables();
  const float scale = sampleRate / kDefaultSampleRate;
  for (int i = 0; i < kCombs; ++i) {
    combLength_[i] = std::min(static_cast<int>(static_cast<float>(kCombBase[i]) * scale),
                              kCombCapacity);
  }
  for (int i = 0; i < kAllpasses; ++i) {
    allpassLength_[i] = std::min(static_cast<int>(static_cast<float>(kAllpassBase[i]) * scale),
                                 kAllpassCapacity);
  }
  clear();
  set(fx_);
}

void Effects::clear() {
  std::memset(ensemble_, 0, sizeof(ensemble_));
  std::memset(delay_, 0, sizeof(delay_));
  std::memset(comb_, 0, sizeof(comb_));
  std::memset(allpass_, 0, sizeof(allpass_));
  std::memset(combDamp_, 0, sizeof(combDamp_));
  delayDamp_ = 0.0f;
  drive_.clear();
}

void Effects::set(const FxSettings& fx) {
  fx_ = fx;
  fx_.delayFeedback = std::min(fx_.delayFeedback, 0.95f);
  fx_.reverbDecay = std::min(fx_.reverbDecay, 0.98f);
  const int len = static_cast<int>(fx_.delaySeconds * sampleRate_);
  delayLength_ = std::clamp(len, 1, kDelayCapacity - 1);
}

void Effects::processEnsemble(float* io) {
  const float blockSeconds = static_cast<float>(kBlockSize) / sampleRate_;
  const float slowPhaseStep = kEnsembleRateSlow * blockSeconds;
  const float fastPhaseStep = kEnsembleRateFast * blockSeconds;
  float target[3];
  float step[3];
  for (int v = 0; v < 3; ++v) {
    ensemblePhase_[v] += slowPhaseStep;
    if (ensemblePhase_[v] >= 1.0f) ensemblePhase_[v] -= 1.0f;
    ensembleFastPhase_[v] += fastPhaseStep;
    if (ensembleFastPhase_[v] >= 1.0f) ensembleFastPhase_[v] -= 1.0f;
    const float seconds = kEnsembleCentreSec +
                          kEnsembleDepthSlowSec * sineLookup(ensemblePhase_[v]) +
                          kEnsembleDepthFastSec * sineLookup(ensembleFastPhase_[v]);
    target[v] = seconds * sampleRate_;
    step[v] = (target[v] - ensembleOffset_[v]) / kBlockSize;
    if (ensembleOffset_[v] == 0.0f) {
      ensembleOffset_[v] = target[v];
      step[v] = 0.0f;
    }
  }
  const float mix = fx_.ensembleMix;
  const float dry = 1.0f - mix * 0.6f;
  const float wet = mix * 0.5f;
  for (int n = 0; n < kBlockSize; ++n) {
    ensemble_[ensembleWrite_] = io[n];
    float sum = 0.0f;
    for (int v = 0; v < 3; ++v) {
      ensembleOffset_[v] += step[v];
      float readPos = static_cast<float>(ensembleWrite_) - ensembleOffset_[v];
      if (readPos < 0.0f) readPos += static_cast<float>(kEnsembleCapacity);
      int i0 = static_cast<int>(readPos);
      if (i0 >= kEnsembleCapacity) i0 -= kEnsembleCapacity;
      const int i1 = (i0 + 1) & (kEnsembleCapacity - 1);
      const float frac = readPos - std::floor(readPos);
      sum += ensemble_[i0] + (ensemble_[i1] - ensemble_[i0]) * frac;
    }
    io[n] = io[n] * dry + sum * wet;
    ensembleWrite_ = (ensembleWrite_ + 1) & (kEnsembleCapacity - 1);
  }
}

void Effects::processDelay(float* io, float mix) {
  const float feedback = fx_.delayFeedback;
  for (int n = 0; n < kBlockSize; ++n) {
    int read = delayWrite_ - delayLength_;
    if (read < 0) read += kDelayCapacity;
    const float echoed = delay_[read];
    delayDamp_ += (echoed - delayDamp_) * 0.45f;  // darkens each repeat
    delay_[delayWrite_] = io[n] + delayDamp_ * feedback + 1e-15f;
    if (++delayWrite_ == kDelayCapacity) delayWrite_ = 0;
    io[n] += echoed * mix;
  }
}

void Effects::processReverb(float* io, float mix) {
  const float decay = fx_.reverbDecay;
  for (int n = 0; n < kBlockSize; ++n) {
    const float input = io[n] * 0.2f;
    float wet = 0.0f;
    for (int c = 0; c < kCombs; ++c) {
      float& slot = comb_[c][combIndex_[c]];
      const float y = slot;
      combDamp_[c] += (y - combDamp_[c]) * 0.6f;
      slot = input + combDamp_[c] * decay + 1e-15f;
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
    io[n] += wet * mix;
  }
}

void Effects::process(float* io) {
  if (fx_.ensembleMix > 0.0f) processEnsemble(io);
  const auto unit = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };
  // Drive first, so the ensemble, echoes and room are of the driven sound.
  const float drive = unit(fx_.drive + driveMod_);
  if (drive > 0.0f || fx_.grit > 0.0f) drive_.process(io, kBlockSize, drive, fx_.grit);
  const float delayMix = unit(fx_.delayMix + delayMod_);
  const float reverbMix = unit(fx_.reverbMix + reverbMod_);
  if (delayMix > 0.0f || delayRouted_) processDelay(io, delayMix);
  if (reverbMix > 0.0f || reverbRouted_) processReverb(io, reverbMix);
}

}  // namespace synth
