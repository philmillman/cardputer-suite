#pragma once
#include <cstdint>

#include "synth/patch.h"

namespace synth {

// Mono effects chain: ensemble, then delay, then reverb. All buffers live in
// this object. There is no PSRAM on the Cardputer-ADV, so kDelayCapacity and
// the reverb sizes set the RAM cost directly.
class Effects {
 public:
  static constexpr int kEnsembleCapacity = 1024;
  static constexpr int kDelayCapacity = 24000;  // 0.75s at 32kHz
  static constexpr int kCombs = 4;
  static constexpr int kAllpasses = 2;
  static constexpr int kCombCapacity = 1500;
  static constexpr int kAllpassCapacity = 620;

  void prepare(float sampleRate);
  void set(const FxSettings& fx);
  void clear();
  void process(float* inout);

 private:
  void processEnsemble(float* inout);
  void processDelay(float* inout);
  void processReverb(float* inout);

  FxSettings fx_;
  float sampleRate_ = kDefaultSampleRate;

  float ensemble_[kEnsembleCapacity];
  int ensembleWrite_ = 0;
  float ensemblePhase_[3] = {0.0f, 0.333f, 0.667f};
  float ensembleFastPhase_[3] = {0.0f, 0.333f, 0.667f};
  float ensembleOffset_[3] = {0.0f, 0.0f, 0.0f};

  // 16-bit, to halve the delay's RAM: Bluetooth needs the room. kDelayScale covers +/-4,
  // well past what the voices reach, at a step 78dB below full scale.
  static constexpr float kDelayScale = 8192.0f;
  int16_t delay_[kDelayCapacity];
  int delayWrite_ = 0;
  int delayLength_ = 1;
  float delayDamp_ = 0.0f;

  float comb_[kCombs][kCombCapacity];
  int combLength_[kCombs] = {};
  int combIndex_[kCombs] = {};
  float combDamp_[kCombs] = {};

  float allpass_[kAllpasses][kAllpassCapacity];
  int allpassLength_[kAllpasses] = {};
  int allpassIndex_[kAllpasses] = {};
};

}  // namespace synth
