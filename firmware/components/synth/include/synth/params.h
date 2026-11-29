#pragma once
#include <cstdint>

#include "synth/patch.h"

namespace synth {

// Every setting of a Preset that can be edited, with the range it's kept in. Preset files,
// the saved user presets and the web preset editor all go through this table, so a value
// out of range can't reach the voices from any of them.
//
// Ids are table order. New settings go at the end of their scope, so files written before
// them still read.
enum class Param : uint8_t {
  // Patch, one per string.
  Engine,
  Gain,
  VelToAmp,
  AmpAttack,
  AmpDecay,
  AmpSustain,
  AmpRelease,
  Cutoff,
  Resonance,
  KeyTrack,
  VelToCutoff,
  FenvAmount,
  FenvAttack,
  FenvDecay,
  FenvSustain,
  FenvRelease,
  VibratoRate,
  VibratoDepth,
  OscCount,
  Detune,
  SubLevel,
  Glide,
  FmRatio,
  FmIndex,
  FmIndexDecay,
  FmIndexSustain,
  // Effects, shared by every string.
  Ensemble,
  DelayMix,
  DelayTime,
  DelayFeedback,
  ReverbMix,
  ReverbDecay,
  Drive,
  Grit,
  // Modulation, shared by every string.
  Lfo1Shape,
  Lfo1Trigger,
  Lfo1Rate,
  Lfo2Shape,
  Lfo2Trigger,
  Lfo2Rate,
  Mod1Source,
  Mod1Target,
  Mod1Amount,
  Mod2Source,
  Mod2Target,
  Mod2Amount,
  Mod3Source,
  Mod3Target,
  Mod3Amount,
  Mod4Source,
  Mod4Target,
  Mod4Amount,
  kCount,
};

constexpr int kParamCount = static_cast<int>(Param::kCount);
constexpr int kPatchParams = static_cast<int>(Param::Ensemble);
constexpr int kFirstModParam = static_cast<int>(Param::Lfo1Shape);
constexpr int kFxParams = kFirstModParam - kPatchParams;
constexpr int kModParams = kParamCount - kFirstModParam;

enum class ParamScope : uint8_t { Patch, Fx, Mod };

// How an editor should lay the range along a slider. The value itself is always linear.
enum class ParamCurve : uint8_t {
  Linear,
  Log,      // min > 0; equal ratios take equal travel
  Squared,  // fine near min, for ranges that start at 0
  Integer,
  Choice,  // one of choiceCount() named values, 0..count-1
};

// Which engines use a Patch setting.
constexpr uint8_t kEnginePad = 1;
constexpr uint8_t kEngineFm = 2;
constexpr uint8_t kEngineMono = 4;
constexpr uint8_t kEngineAll = kEnginePad | kEngineFm | kEngineMono;
constexpr uint8_t engineBit(Engine e) { return static_cast<uint8_t>(1u << static_cast<int>(e)); }

struct ParamInfo {
  const char* key;    // in preset files, e.g. "amp.attack"
  const char* label;  // e.g. "Attack"
  const char* group;  // e.g. "Amp envelope"
  const char* unit;   // "s", "Hz", "oct", "cents", "" ...
  float min;
  float max;
  ParamScope scope;
  ParamCurve curve;
  uint8_t engines;  // kEngine* bits; kEngineAll for effects
};

const ParamInfo& paramInfo(Param p);
inline const ParamInfo& paramInfo(int id) { return paramInfo(static_cast<Param>(id)); }
// -1 when no setting has that key.
int findParam(const char* key);
// Into the setting's range. NaN becomes the minimum, and integer settings round.
float clampParam(Param p, float value);

// Patch settings read and write `string` (0..kVoices-1); effects ignore it.
float getParam(const Preset& preset, int string, Param p);
void setParam(Preset& preset, int string, Param p, float value);
float getParam(const Patch& patch, Param p);
void setParam(Patch& patch, Param p, float value);
float getParam(const FxSettings& fx, Param p);
void setParam(FxSettings& fx, Param p, float value);
float getParam(const ModSettings& mod, Param p);
void setParam(ModSettings& mod, Param p, float value);

// A Choice setting's values: a key for files ("tilt_x") and a label for screens
// ("Tilt X"). Count 0 for any other setting.
int choiceCount(Param p);
const char* choiceKey(Param p, int value);
const char* choiceLabel(Param p, int value);
// -1 when `text` isn't one of the keys.
int findChoice(Param p, const char* text);

// Every setting into its range, in place.
void clampPreset(Preset& preset);

// Every setting equal (padding and the name aside).
bool samePatch(const Patch& a, const Patch& b);
bool sameFx(const FxSettings& a, const FxSettings& b);
bool sameMod(const ModSettings& a, const ModSettings& b);

// "pad", "fm", "mono".
const char* engineKey(Engine e);
bool parseEngine(const char* text, Engine& out);

}  // namespace synth
