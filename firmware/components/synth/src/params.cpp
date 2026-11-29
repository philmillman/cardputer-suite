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
    {"drive", "Drive", "Effects", "", 0.0f, 1.0f, S::Fx, C::Linear, kEngineAll},
    {"grit", "Grit", "Effects", "", 0.0f, 1.0f, S::Fx, C::Squared, kEngineAll},
    {"lfo1.shape", "Shape", "LFO 1", "", 0.0f, 5.0f, S::Mod, C::Choice, kEngineAll},
    {"lfo1.trigger", "Restart", "LFO 1", "", 0.0f, 2.0f, S::Mod, C::Choice, kEngineAll},
    {"lfo1.rate", "Rate", "LFO 1", "Hz", 0.02f, 20.0f, S::Mod, C::Log, kEngineAll},
    {"lfo2.shape", "Shape", "LFO 2", "", 0.0f, 5.0f, S::Mod, C::Choice, kEngineAll},
    {"lfo2.trigger", "Restart", "LFO 2", "", 0.0f, 2.0f, S::Mod, C::Choice, kEngineAll},
    {"lfo2.rate", "Rate", "LFO 2", "Hz", 0.02f, 20.0f, S::Mod, C::Log, kEngineAll},
    {"mod1.source", "1 from", "Routing", "", 0.0f, 9.0f, S::Mod, C::Choice, kEngineAll},
    {"mod1.target", "1 to", "Routing", "", 0.0f, 11.0f, S::Mod, C::Choice, kEngineAll},
    {"mod1.amount", "1 amount", "Routing", "", -1.0f, 1.0f, S::Mod, C::Linear, kEngineAll},
    {"mod2.source", "2 from", "Routing", "", 0.0f, 9.0f, S::Mod, C::Choice, kEngineAll},
    {"mod2.target", "2 to", "Routing", "", 0.0f, 11.0f, S::Mod, C::Choice, kEngineAll},
    {"mod2.amount", "2 amount", "Routing", "", -1.0f, 1.0f, S::Mod, C::Linear, kEngineAll},
    {"mod3.source", "3 from", "Routing", "", 0.0f, 9.0f, S::Mod, C::Choice, kEngineAll},
    {"mod3.target", "3 to", "Routing", "", 0.0f, 11.0f, S::Mod, C::Choice, kEngineAll},
    {"mod3.amount", "3 amount", "Routing", "", -1.0f, 1.0f, S::Mod, C::Linear, kEngineAll},
    {"mod4.source", "4 from", "Routing", "", 0.0f, 9.0f, S::Mod, C::Choice, kEngineAll},
    {"mod4.target", "4 to", "Routing", "", 0.0f, 11.0f, S::Mod, C::Choice, kEngineAll},
    {"mod4.amount", "4 amount", "Routing", "", -1.0f, 1.0f, S::Mod, C::Linear, kEngineAll},
};

static_assert(static_cast<int>(LfoShape::kCount) == 6, "lfoN.shape's range");
static_assert(static_cast<int>(LfoTrigger::kCount) == 3, "lfoN.trigger's range");
static_assert(static_cast<int>(ModSource::kCount) == 10, "modN.source's range");
static_assert(static_cast<int>(ModTarget::kCount) == 12, "modN.target's range");

struct Choice {
  const char* key;
  const char* label;
};
const Choice kEngineChoices[] = {{"pad", "Pad"}, {"fm", "FM"}, {"mono", "Mono"}};
const Choice kShapeChoices[] = {{"sine", "Sine"},     {"triangle", "Triangle"},
                                {"ramp", "Ramp"},     {"square", "Square"},
                                {"sample_hold", "S&H"}, {"smooth", "Smooth"}};
const Choice kTriggerChoices[] = {{"free", "Free"}, {"note", "Note"}, {"shake", "Shake"}};
const Choice kSourceChoices[] = {
    {"off", "Off"},           {"lfo1", "LFO 1"},         {"lfo2", "LFO 2"},
    {"tilt_x", "Tilt X"},     {"tilt_y", "Tilt Y"},      {"shake", "Shake"},
    {"velocity", "Velocity"}, {"key", "Key"},            {"mod_wheel", "Mod wheel"},
    {"pressure", "Pressure"},
};
const Choice kTargetChoices[] = {
    {"pitch", "Pitch"},          {"cutoff", "Cutoff"},       {"resonance", "Resonance"},
    {"level", "Level"},          {"fm_index", "FM index"},   {"detune", "Detune"},
    {"sub_level", "Sub octave"}, {"vibrato", "Vibrato"},     {"lfo1_rate", "LFO 1 rate"},
    {"delay_mix", "Delay mix"},  {"reverb_mix", "Reverb mix"}, {"drive", "Drive"},
};

// The choices for `p`, and how many, or null.
const Choice* choicesFor(Param p, int& count) {
  const int id = static_cast<int>(p);
  if (p == Param::Engine) {
    count = 3;
    return kEngineChoices;
  }
  if (id >= kFirstModParam && id < kFirstModParam + 6) {
    if ((id - kFirstModParam) % 3 == 0) {
      count = 6;
      return kShapeChoices;
    }
    if ((id - kFirstModParam) % 3 == 1) {
      count = 3;
      return kTriggerChoices;
    }
  }
  if (id >= kFirstModParam + 6 && id < kParamCount) {
    const int field = (id - kFirstModParam - 6) % 3;
    if (field == 0) {
      count = 10;
      return kSourceChoices;
    }
    if (field == 1) {
      count = 12;
      return kTargetChoices;
    }
  }
  count = 0;
  return nullptr;
}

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
    case Param::Drive: return &fx.drive;
    case Param::Grit: return &fx.grit;
    default: return nullptr;
  }
}

}  // namespace

int choiceCount(Param p) {
  int count = 0;
  choicesFor(p, count);
  return count;
}

const char* choiceKey(Param p, int value) {
  int count = 0;
  const Choice* c = choicesFor(p, count);
  if (!c) return "";
  return c[value >= 0 && value < count ? value : 0].key;
}

const char* choiceLabel(Param p, int value) {
  int count = 0;
  const Choice* c = choicesFor(p, count);
  if (!c) return "";
  return c[value >= 0 && value < count ? value : 0].label;
}

int findChoice(Param p, const char* text) {
  int count = 0;
  const Choice* c = choicesFor(p, count);
  for (int i = 0; i < count; ++i) {
    if (std::strcmp(text, c[i].key) == 0) return i;
  }
  return -1;
}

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

float getParam(const ModSettings& mod, Param p) {
  const int id = static_cast<int>(p) - kFirstModParam;
  if (id < 0 || id >= kModParams) return 0.0f;
  if (id < 6) {
    const ModLfo& lfo = mod.lfo[id / 3];
    switch (id % 3) {
      case 0: return static_cast<float>(lfo.shape);
      case 1: return static_cast<float>(lfo.trigger);
      default: return lfo.rateHz;
    }
  }
  const ModRoute& route = mod.route[(id - 6) / 3];
  switch ((id - 6) % 3) {
    case 0: return static_cast<float>(route.source);
    case 1: return static_cast<float>(route.target);
    default: return route.amount;
  }
}

void setParam(ModSettings& mod, Param p, float value) {
  const int id = static_cast<int>(p) - kFirstModParam;
  if (id < 0 || id >= kModParams) return;
  value = clampParam(p, value);
  const int n = static_cast<int>(value);
  if (id < 6) {
    ModLfo& lfo = mod.lfo[id / 3];
    switch (id % 3) {
      case 0: lfo.shape = static_cast<LfoShape>(n); break;
      case 1: lfo.trigger = static_cast<LfoTrigger>(n); break;
      default: lfo.rateHz = value; break;
    }
    return;
  }
  ModRoute& route = mod.route[(id - 6) / 3];
  switch ((id - 6) % 3) {
    case 0: route.source = static_cast<ModSource>(n); break;
    case 1: route.target = static_cast<ModTarget>(n); break;
    default: route.amount = value; break;
  }
}

float getParam(const Preset& preset, int string, Param p) {
  if (paramInfo(p).scope == ParamScope::Fx) return getParam(preset.fx, p);
  if (paramInfo(p).scope == ParamScope::Mod) return getParam(preset.mod, p);
  if (string < 0 || string >= kVoices) string = 0;
  return getParam(preset.patches[string], p);
}

void setParam(Preset& preset, int string, Param p, float value) {
  if (paramInfo(p).scope == ParamScope::Fx) {
    setParam(preset.fx, p, value);
    return;
  }
  if (paramInfo(p).scope == ParamScope::Mod) {
    setParam(preset.mod, p, value);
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
  for (int i = kPatchParams; i < kFirstModParam; ++i) {
    const Param p = static_cast<Param>(i);
    setParam(preset.fx, p, getParam(preset.fx, p));
  }
  for (int i = kFirstModParam; i < kParamCount; ++i) {
    const Param p = static_cast<Param>(i);
    setParam(preset.mod, p, getParam(preset.mod, p));
  }
}

bool samePatch(const Patch& a, const Patch& b) {
  for (int i = 0; i < kPatchParams; ++i) {
    if (getParam(a, static_cast<Param>(i)) != getParam(b, static_cast<Param>(i))) return false;
  }
  return true;
}

bool sameFx(const FxSettings& a, const FxSettings& b) {
  for (int i = kPatchParams; i < kFirstModParam; ++i) {
    if (getParam(a, static_cast<Param>(i)) != getParam(b, static_cast<Param>(i))) return false;
  }
  return true;
}

bool sameMod(const ModSettings& a, const ModSettings& b) {
  for (int i = kFirstModParam; i < kParamCount; ++i) {
    if (getParam(a, static_cast<Param>(i)) != getParam(b, static_cast<Param>(i))) return false;
  }
  return true;
}

const char* engineKey(Engine e) { return choiceKey(Param::Engine, static_cast<int>(e)); }

bool parseEngine(const char* text, Engine& out) {
  const int i = findChoice(Param::Engine, text);
  if (i < 0) return false;
  out = static_cast<Engine>(i);
  return true;
}

}  // namespace synth
