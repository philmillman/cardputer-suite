#pragma once
#include <cstdint>

#include "synth/params.h"
#include "synth/patch.h"

namespace synth {

// ---- Binary, for the board's own files: the saved user presets and Sequencer projects.
// Each setting is a little-endian float in Param order, after a count of how many there
// are, so a file from before a setting was added still reads (the new one keeps its
// default). Every value read is clamped into its range.

// count, then the floats.
constexpr int kPatchBytes = 1 + kPatchParams * 4;
constexpr int kFxBytes = 1 + kFxParams * 4;
constexpr int kModBytes = 1 + kModParams * 4;
// version, perString, the effects, all six patches, then the modulation (version 2 on).
constexpr int kPresetBytes = 2 + kFxBytes + kVoices * kPatchBytes + kModBytes;
// What a preset took before it had modulation, as older saved user presets hold it: six
// effect settings then, before drive and grit.
constexpr int kPresetBytesV1 = 2 + (1 + 6 * 4) + kVoices * kPatchBytes;

// Each returns the bytes written, or 0 if `size` is too small.
int encodePatch(const Patch& patch, uint8_t* out, int size);
int encodeFx(const FxSettings& fx, uint8_t* out, int size);
int encodeMod(const ModSettings& mod, uint8_t* out, int size);
int encodePreset(const Preset& preset, uint8_t* out, int size);
// Each returns the bytes read, or 0 if the data is short or isn't one. `out` is only
// written on success. The preset's name is left alone.
int decodePatch(const uint8_t* data, int size, Patch& out);
int decodeFx(const uint8_t* data, int size, FxSettings& out);
int decodeMod(const uint8_t* data, int size, ModSettings& out);
int decodePreset(const uint8_t* data, int size, Preset& out);

// ---- Text, for the SD card and the web preset editor: "key = value" lines, # comments.
//
//   # Bay Mud preset
//   format = 1
//   name = Glass Fog 2
//   per_string = no
//   ensemble = 0.25
//   ...                  effects, the modulation (when it routes anything), then the patch
//                        every string plays
//
// With per_string = yes the patch settings come in [string 1] .. [string 6] sections,
// string 1 being the high string. Patch settings before the first section apply to every
// string. Unknown keys are skipped and missing ones keep their defaults.

constexpr int kPresetFormat = 1;
constexpr int kPresetTextMax = 8192;  // the longest a written preset can be
constexpr int kPresetNameMax = 16;

// Returns the length written (without the terminator), or 0 if `size` is too small.
int writePresetText(const Preset& preset, const char* name, char* out, int size);
// False if the text has no preset settings in it at all. `name` gets the name line, or ""
// when there is none. The preset's own name pointer is left alone.
bool parsePresetText(const char* text, int length, Preset& out, char* name, int nameSize);

}  // namespace synth
