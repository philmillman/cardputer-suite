#pragma once
#include <cstdint>
#include <cstring>

#include "synth/preset_io.h"

// A preset as binary version 1 wrote it: six effect settings, before drive and grit, and no
// modulation after the patches. kPresetBytesV1 long.
inline void encodeV1(const synth::Preset& preset, uint8_t* out) {
  uint8_t now[synth::kPresetBytes];
  synth::encodePreset(preset, now, sizeof(now));
  now[0] = 1;
  constexpr int kOldFx = 6;
  now[2] = kOldFx;
  const int fxEnd = 2 + 1 + synth::kFxParams * 4;
  const int oldFxEnd = 2 + 1 + kOldFx * 4;
  std::memcpy(out, now, static_cast<size_t>(oldFxEnd));
  std::memcpy(out + oldFxEnd, now + fxEnd, synth::kVoices * synth::kPatchBytes);
}
