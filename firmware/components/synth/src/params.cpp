#include "synth/params.h"

#include <cmath>
#include <cstring>

namespace synth {
namespace {

using C = ParamCurve;
using S = ParamScope;
constexpr uint8_t kFilter = kEnginePad | kEngineMono;

// Ranges hold every factory preset with room to spare, and stop where the DSP would clamp
// anyway: the filter at 0.45 of 32kHz, the delay inside its buffer, feedback and reverb
// decay short of running away. Nothing here costs more CPU than the factory pads, whose
// three saws per voice are the most any patch can ask for.
const ParamInfo kParams[kParamCount] = {
    {"engine", "Engine", "Engine", "", 0.0f, 2.0f, S::Patch, C::Choice, kEngineAll},
    {"gain", "Level", "Output", "", 0.0f, 1.0f, S::Patch, C::Linear, kEngineAll},
    {"vel_to_amp", "Velocity", "Output", "", 0.0f, 1.0f, S::Patch, C::Linear, kEngineAll},
    {"amp.attack", "Attack", "Amp envelope", "s", 0.0001f, 10.0f, S::Patch, C::Log, kEngineAll},
    {"amp.decay", "Decay", "Amp envelope", "s", 0.001f, 10.0f, S::Patch, C::Log, kEngineAll},
    {"amp.sustain", "Sustain", "Amp envelope", "", 0.0f, 1.0f, S::Patch, C::Linear, kEngineAll},
    {"amp.release", "Release", "Amp envelope", "s", 0.001f, 10.0f, S::Patch, C::Log, kEngineAll},
    {"cutoff", "Cutoff", "Filter", "Hz", 20.0f, 14400.0f, S::Patch, C::Log, kFilter},
    {"resonance", "Resonance", "Filter", "", 0.0f, 0.95f, S::Patch, C::Linear, kFilter},
    {"key_track", "Key tracking", "Filter", "oct/oct", 0.0f, 1.0f, S::Patch, C::Linear, kFilter},
    {"vel_to_cutoff", "Velocity", "Filter", "oct", 0.0f, 4.0f, S::Patch, C::Linear, kFilter},
    {"fenv.amount", "Amount", "Filter envelope", "oct", -4.0f, 6.0f, S::Patch, C::Linear, kFilter},
    {"fenv.attack", "Attack", "Filter envelope", "s", 0.0001f, 10.0f, S::Patch, C::Log, kFilter},
    {"fenv.decay", "Decay", "Filter envelope", "s", 0.001f, 10.0f, S::Patch, C::Log, kFilter},
    {"fenv.sustain", "Sustain", "Filter envelope", "", 0.0f, 1.0f, S::Patch, C::Linear, kFilter},
    {"fenv.release", "Release", "Filter envelope", "s", 0.001f, 10.0f, S::Patch, C::Log, kFilter},
    {"vibrato.rate", "Rate", "Vibrato", "Hz", 0.1f, 12.0f, S::Patch, C::Linear, kEngineAll},
    {"vibrato.depth", "Depth", "Vibrato", "cents", 0.0f, 100.0f, S::Patch, C::Squared, kEngineAll},
    {"osc_count", "Saws", "Pad", "", 1.0f, 3.0f, S::Patch, C::Integer, kEnginePad},
    {"detune", "Detune", "Pad", "cents", 0.0f, 50.0f, S::Patch, C::Squared, kEnginePad},
    {"sub_level", "Sub octave", "Mono", "", 0.0f, 1.0f, S::Patch, C::Linear, kEngineMono},
    {"glide", "Glide", "Mono", "s", 0.0f, 1.0f, S::Patch, C::Squared, kEngineMono},
    {"fm.ratio", "Ratio", "FM", "", 0.25f, 16.0f, S::Patch, C::Log, kEngineFm},
    {"fm.index", "Index", "FM", "", 0.0f, 12.0f, S::Patch, C::Squared, kEngineFm},
    {"fm.index_decay", "Index decay", "FM", "s", 0.01f, 10.0f, S::Patch, C::Log, kEngineFm},
    {"fm.index_sustain", "Index sustain", "FM", "", 0.0f, 1.0f, S::Patch, C::Linear, kEngineFm},
    {"ensemble", "Ensemble", "Effects", "", 0.0f, 1.0f, S::Fx, C::Linear, kEngineAll},
    {"delay.mix", "Delay mix", "Effects", "", 0.0f, 1.0f, S::Fx, C::Linear, kEngineAll},
    {"delay.time", "Delay time", "Effects", "s", 0.05f, 0.74f, S::Fx, C::Linear, kEngineAll},
    {"delay.feedback", "Feedback", "Effects", "", 0.0f, 0.95f, S::Fx, C::Linear, kEngineAll},
    {"reverb.mix", "Reverb mix", "Effects", "", 0.0f, 1.0f, S::Fx, C::Linear, kEngineAll},
    {"reverb.decay", "Reverb decay", "Effects", "", 0.0f, 0.98f, S::Fx, C::Linear, kEngineAll},
};

float* patchField(Patch& patch, Param p) {
  switch (p) {
    case Param::Gain: return &patch.gain;
    case Param::VelToAmp: return &patch.velToAmp;
    case Param::AmpAttack: return &patch.amp.attack;
    case Param::AmpDecay: return &patch.amp.decay;
    case Param::AmpSustain: return &patch.amp.sustain;
    case Param::AmpRelease: return &patch.amp.release;
    case Param::Cutoff: return &patch.cutoffHz;
    case Param::Resonance: return &patch.resonance;
    case Param::KeyTrack: return &patch.keyTrack;
    case Param::VelToCutoff: return &patch.velToCutoffOctaves;
    case Param::FenvAmount: return &patch.filterEnvOctaves;
    case Param::FenvAttack: return &patch.filterEnv.attack;
    case Param::FenvDecay: return &patch.filterEnv.decay;
    case Param::FenvSustain: return &patch.filterEnv.sustain;
    case Param::FenvRelease: return &patch.filterEnv.release;
    case Param::VibratoRate: return &patch.vibratoHz;
    case Param::VibratoDepth: return &patch.vibratoCents;
    case Param::Detune: return &patch.detuneCents;
    case Param::SubLevel: return &patch.subLevel;
    case Param::Glide: return &patch.glideSeconds;
    case Param::FmRatio: return &patch.fmRatio;
    case Param::FmIndex: return &patch.fmIndex;
    case Param::FmIndexDecay: return &patch.fmIndexDecay;
    case Param::FmIndexSustain: return &patch.fmIndexSustain;
    default: return nullptr;
  }
}

float* fxField(FxSettings& fx, Param p) {
  switch (p) {
    case Param::Ensemble: return &fx.ensembleMix;
    case Param::DelayMix: return &fx.delayMix;
    case Param::DelayTime: return &fx.delaySeconds;
    case Param::DelayFeedback: return &fx.delayFeedback;
    case Param::ReverbMix: return &fx.reverbMix;
    case Param::ReverbDecay: return &fx.reverbDecay;
    default: return nullptr;
  }
}

const char* const kEngineKeys[] = {"pad", "fm", "mono"};

}  // namespace

const ParamInfo& paramInfo(Param p) {
  int id = static_cast<int>(p);
  if (id < 0 || id >= kParamCount) id = 0;
  return kParams[id];
}

int findParam(const char* key) {
  for (int i = 0; i < kParamCount; ++i) {
    if (std::strcmp(kParams[i].key, key) == 0) return i;
  }
  return -1;
}

float clampParam(Param p, float value) {
  const ParamInfo& info = paramInfo(p);
  if (std::isnan(value)) return info.min;
  if (info.curve == ParamCurve::Integer || info.curve == ParamCurve::Choice) {
    value = std::round(value);
  }
  if (value < info.min) return info.min;
  if (value > info.max) return info.max;
  return value;
}

float getParam(const Patch& patch, Param p) {
  if (p == Param::Engine) return static_cast<float>(patch.engine);
  if (p == Param::OscCount) return static_cast<float>(patch.oscCount);
  const float* f = patchField(const_cast<Patch&>(patch), p);
  return f ? *f : 0.0f;
}

void setParam(Patch& patch, Param p, float value) {
  value = clampParam(p, value);
  if (p == Param::Engine) {
    patch.engine = static_cast<Engine>(static_cast<int>(value));
  } else if (p == Param::OscCount) {
    patch.oscCount = static_cast<uint8_t>(value);
  } else if (float* f = patchField(patch, p)) {
    *f = value;
  }
}

float getParam(const FxSettings& fx, Param p) {
  const float* f = fxField(const_cast<FxSettings&>(fx), p);
  return f ? *f : 0.0f;
}

void setParam(FxSettings& fx, Param p, float value) {
  if (float* f = fxField(fx, p)) *f = clampParam(p, value);
}

float getParam(const Preset& preset, int string, Param p) {
  if (paramInfo(p).scope == ParamScope::Fx) return getParam(preset.fx, p);
  if (string < 0 || string >= kVoices) string = 0;
  return getParam(preset.patches[string], p);
}

void setParam(Preset& preset, int string, Param p, float value) {
  if (paramInfo(p).scope == ParamScope::Fx) {
    setParam(preset.fx, p, value);
    return;
  }
  if (string < 0 || string >= kVoices) return;
  setParam(preset.patches[string], p, value);
}

void clampPreset(Preset& preset) {
  for (Patch& patch : preset.patches) {
    if (static_cast<int>(patch.engine) > 2) patch.engine = Engine::Pad;
    for (int i = 0; i < kPatchParams; ++i) {
      const Param p = static_cast<Param>(i);
      setParam(patch, p, getParam(patch, p));
    }
  }
  for (int i = kPatchParams; i < kParamCount; ++i) {
    const Param p = static_cast<Param>(i);
    setParam(preset.fx, p, getParam(preset.fx, p));
  }
}

bool samePatch(const Patch& a, const Patch& b) {
  for (int i = 0; i < kPatchParams; ++i) {
    if (getParam(a, static_cast<Param>(i)) != getParam(b, static_cast<Param>(i))) return false;
  }
  return true;
}

bool sameFx(const FxSettings& a, const FxSettings& b) {
  for (int i = kPatchParams; i < kParamCount; ++i) {
    if (getParam(a, static_cast<Param>(i)) != getParam(b, static_cast<Param>(i))) return false;
  }
  return true;
}

const char* engineKey(Engine e) {
  const int i = static_cast<int>(e);
  return i >= 0 && i < 3 ? kEngineKeys[i] : kEngineKeys[0];
}

bool parseEngine(const char* text, Engine& out) {
  for (int i = 0; i < 3; ++i) {
    if (std::strcmp(text, kEngineKeys[i]) == 0) {
      out = static_cast<Engine>(i);
      return true;
    }
  }
  return false;
}

}  // namespace synth
