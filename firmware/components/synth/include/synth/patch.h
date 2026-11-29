#pragma once
#include <cstdint>

#include "synth/mod.h"

namespace synth {

constexpr int kVoices = 6;
constexpr int kBlockSize = 64;
constexpr float kDefaultSampleRate = 32000.0f;

enum class Engine : uint8_t { Pad, Fm, Mono };

struct Adsr {
  float attack = 0.01f;  // seconds
  float decay = 0.2f;    // seconds
  float sustain = 0.8f;  // 0..1
  float release = 0.2f;  // seconds
};

struct Patch {
  Engine engine = Engine::Pad;
  float gain = 0.5f;
  Adsr amp;
  float velToAmp = 0.5f;  // 0: ignore velocity, 1: full range

  // Filter, used by Pad and Mono.
  float cutoffHz = 2000.0f;
  float resonance = 0.2f;  // 0..1
  Adsr filterEnv;
  float filterEnvOctaves = 0.0f;
  float keyTrack = 0.5f;
  float velToCutoffOctaves = 0.0f;

  float vibratoHz = 5.0f;
  float vibratoCents = 0.0f;

  // Pad: 1-3 detuned saws. Lower oscCount is the first thing to cut if the
  // six-voice CPU budget is exceeded on the device.
  uint8_t oscCount = 3;
  float detuneCents = 8.0f;

  // Mono: saw plus a square one octave down, with glide between notes on the
  // same string.
  float subLevel = 0.0f;
  float glideSeconds = 0.0f;

  // FM: two operators, modulator into carrier.
  float fmRatio = 1.0f;
  float fmIndex = 1.0f;       // peak modulation index
  float fmIndexDecay = 0.5f;  // seconds, index falls towards fmIndexSustain
  float fmIndexSustain = 0.1f;
};

struct FxSettings {
  float ensembleMix = 0.0f;  // 0..1
  float delayMix = 0.0f;     // 0..1
  float delaySeconds = 0.4f;
  float delayFeedback = 0.4f;  // 0..0.95
  float reverbMix = 0.0f;      // 0..1
  float reverbDecay = 0.8f;    // 0..0.98
  float drive = 0.0f;  // 0..1, saturation before everything else (synth/drive.h)
  float grit = 0.0f;   // 0..1, fewer samples and fewer bits after it
};

struct Preset {
  const char* name = "";
  bool perString = false;  // false: every string uses patches[0]
  Patch patches[kVoices];
  FxSettings fx;
  ModSettings mod;  // shared by every string
};

constexpr int kFactoryPresets = 16;
const Preset& factoryPreset(int index);

}  // namespace synth
