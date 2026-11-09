#pragma once
#include <cstdint>

#include "synth/patch.h"

namespace synth {

// A few controls over a factory preset, so a sound can be adjusted without a full patch
// editor. Each value is 0..100.
//
// Tone macros are relative: 50 leaves the preset as designed. Glide and the effects are
// absolute, and start at whatever the preset has.
enum class Macro : uint8_t {
  Brightness,  // filter cutoff ±2 octaves; FM index
  Resonance,   // filter resonance; nothing on FM
  Attack,      // amp and filter attack, /8 to x8
  Release,     // amp and filter release, /4 to x4
  Character,   // Pad detune, FM index decay, Mono sub level
  Glide,       // 0-400ms, Mono only
  Ensemble,
  DelayMix,
  DelayTime,  // 50-740ms
  DelayFeedback,
  ReverbMix,
  ReverbDecay,
  kCount,
};

constexpr int kMacroCount = static_cast<int>(Macro::kCount);

struct Macros {
  uint8_t value[kMacroCount] = {};
  uint8_t& operator[](Macro m) { return value[static_cast<int>(m)]; }
  uint8_t operator[](Macro m) const { return value[static_cast<int>(m)]; }
  bool operator==(const Macros& o) const;
  bool operator!=(const Macros& o) const { return !(*this == o); }
};

const char* macroName(Macro m);
bool macroIsRelative(Macro m);
// False when the preset has nothing for the macro to change, e.g. resonance on FM.
bool macroApplies(Macro m, const Preset& preset);

// The macros that leave `preset` exactly as it is.
Macros presetMacros(const Preset& preset);
// `out` is `base` with the macros applied. A macro left at its preset value changes
// nothing, so an unedited preset sounds exactly like the factory one.
void applyMacros(const Preset& base, const Macros& macros, Preset& out);
// e.g. "+12", "35%", "420 ms".
void formatMacro(Macro m, uint8_t value, char* out, int size);

}  // namespace synth
