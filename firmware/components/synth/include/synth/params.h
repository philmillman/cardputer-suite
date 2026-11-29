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
  kCount,
};

constexpr int kParamCount = static_cast<int>(Param::kCount);
constexpr int kPatchParams = static_cast<int>(Param::Ensemble);
constexpr int kFxParams = kParamCount - kPatchParams;

enum class ParamScope : uint8_t { Patch, Fx };

// How an editor should lay the range along a slider. The value itself is always linear.
enum class ParamCurve : uint8_t {
  Linear,
  Log,      // min > 0; equal ratios take equal travel
  Squared,  // fine near min, for ranges that start at 0
  Integer,
  Choice,  // Engine: 0 Pad, 1 FM, 2 Mono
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

// Every setting into its range, in place.
void clampPreset(Preset& preset);

// Every setting equal (padding and the name aside).
bool samePatch(const Patch& a, const Patch& b);
bool sameFx(const FxSettings& a, const FxSettings& b);

// "pad", "fm", "mono".
const char* engineKey(Engine e);
bool parseEngine(const char* text, Engine& out);

}  // namespace synth
