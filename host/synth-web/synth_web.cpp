// The Bay Mud synth on its own, as a standalone WebAssembly module for the web preset
// editor (web/src/presets). The same code as the firmware's, so a preset sounds in the
// browser as it will on the board.
//
// One module does two jobs, each in its own instance:
//   - on the page, it holds the preset being edited, reads and writes preset files, and
//     describes every setting (sw_params_json), so the page has no table of its own;
//   - in the AudioWorklet, it plays: sw_audio_*.
// The page hands the worklet the edited preset as bytes (synth/preset_io.h).
#include <emscripten/emscripten.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "midi/event.h"
#include "synth/guitar_input.h"
#include "synth/params.h"
#include "synth/preset_io.h"
#include "synth/synth.h"

using namespace synth;

namespace {

// ---- The page's preset

Preset gPreset = factoryPreset(0);
char gName[64] = "";
char gText[kPresetTextMax + 1];
uint8_t gBytes[kPresetBytes];
char gJson[16384];

// Appends to gJson, escaping nothing: every string in the table is plain ASCII.
int gJsonLength = 0;
void json(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void json(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  const int room = static_cast<int>(sizeof(gJson)) - gJsonLength;
  const int n = std::vsnprintf(gJson + gJsonLength, static_cast<size_t>(room), fmt, args);
  va_end(args);
  if (n > 0 && n < room) gJsonLength += n;
}

const char* scopeName(ParamScope s) {
  switch (s) {
    case ParamScope::Fx: return "fx";
    case ParamScope::Mod: return "mod";
    default: return "patch";
  }
}

const char* curveName(ParamCurve c) {
  switch (c) {
    case ParamCurve::Log: return "log";
    case ParamCurve::Squared: return "squared";
    case ParamCurve::Integer: return "integer";
    case ParamCurve::Choice: return "choice";
    default: return "linear";
  }
}

// ---- The worklet's synth

Synth* gSynth = nullptr;
GuitarInput* gInput = nullptr;
Preset gPlaying;
float gBlockMs = 2.0f;
// The board's motion, as the page's tilt pad and Shake button play it.
float gTiltX = 0.0f;
float gTiltY = 0.0f;
float gShake = 0.0f;
uint32_t gShakes = 0;
float gShakeDecay = 1.0f;  // per block
constexpr int kMaxFrames = 1024;
float gOut[kMaxFrames];

}  // namespace

extern "C" {

// ---- Page

// {"voices":6,"format":1,"nameMax":16,"factory":[...],"params":[{...}]}
EMSCRIPTEN_KEEPALIVE const char* sw_params_json() {
  if (gJsonLength) return gJson;
  json("{\"voices\":%d,\"format\":%d,\"nameMax\":%d,\"presetBytes\":%d,\"factory\":[", kVoices,
       kPresetFormat, kPresetNameMax, kPresetBytes);
  for (int i = 0; i < kFactoryPresets; ++i) {
    json("%s\"%s\"", i ? "," : "", factoryPreset(i).name);
  }
  json("],\"engines\":[\"pad\",\"fm\",\"mono\"],\"params\":[");
  for (int i = 0; i < kParamCount; ++i) {
    const ParamInfo& p = paramInfo(i);
    json("%s{\"id\":%d,\"key\":\"%s\",\"label\":\"%s\",\"group\":\"%s\",\"unit\":\"%s\","
         "\"min\":%.9g,\"max\":%.9g,\"scope\":\"%s\",\"curve\":\"%s\",\"engines\":%d",
         i ? "," : "", i, p.key, p.label, p.group, p.unit, static_cast<double>(p.min),
         static_cast<double>(p.max), scopeName(p.scope), curveName(p.curve), p.engines);
    // A choice's values, in order: [{"key":"tilt_x","label":"Tilt X"}, ...]
    const auto param = static_cast<Param>(i);
    if (choiceCount(param) > 0) {
      json(",\"choices\":[");
      for (int c = 0; c < choiceCount(param); ++c) {
        json("%s{\"key\":\"%s\",\"label\":\"%s\"}", c ? "," : "", choiceKey(param, c),
             choiceLabel(param, c));
      }
      json("]");
    }
    json("}");
  }
  json("]}");
  return gJson;
}

EMSCRIPTEN_KEEPALIVE char* sw_name() { return gName; }
EMSCRIPTEN_KEEPALIVE char* sw_text() { return gText; }

EMSCRIPTEN_KEEPALIVE void sw_load_factory(int index) {
  gPreset = factoryPreset(index);
  std::snprintf(gName, sizeof(gName), "%s", gPreset.name);
}

// Parses `length` bytes of sw_text() into the preset. 0 if it isn't one.
EMSCRIPTEN_KEEPALIVE int sw_load_text(int length) {
  if (length < 0 || length > kPresetTextMax) return 0;
  gText[length] = '\0';
  Preset parsed;
  char name[sizeof(gName)];
  if (!parsePresetText(gText, length, parsed, name, sizeof(name))) return 0;
  gPreset = parsed;
  std::snprintf(gName, sizeof(gName), "%s", name);
  return 1;
}

// Writes the preset, named sw_name(), into sw_text(). Returns its length.
EMSCRIPTEN_KEEPALIVE int sw_save_text() {
  return writePresetText(gPreset, gName, gText, sizeof(gText));
}

EMSCRIPTEN_KEEPALIVE float sw_get(int string, int id) {
  if (id < 0 || id >= kParamCount) return 0.0f;
  return getParam(gPreset, string, static_cast<Param>(id));
}

// Returns the value as kept, after clamping.
EMSCRIPTEN_KEEPALIVE float sw_set(int string, int id, float value) {
  if (id < 0 || id >= kParamCount) return 0.0f;
  setParam(gPreset, string, static_cast<Param>(id), value);
  return getParam(gPreset, string, static_cast<Param>(id));
}

EMSCRIPTEN_KEEPALIVE int sw_get_per_string() { return gPreset.perString ? 1 : 0; }

// Turning per-string on starts every string from the first one's sound.
EMSCRIPTEN_KEEPALIVE void sw_set_per_string(int on) {
  if (on && !gPreset.perString) {
    for (int s = 1; s < kVoices; ++s) gPreset.patches[s] = gPreset.patches[0];
  }
  gPreset.perString = on != 0;
}

// `to` -1 copies to every string.
EMSCRIPTEN_KEEPALIVE void sw_copy_string(int from, int to) {
  if (from < 0 || from >= kVoices) return;
  for (int s = 0; s < kVoices; ++s) {
    if ((to < 0 || s == to) && s != from) gPreset.patches[s] = gPreset.patches[from];
  }
}

// The preset as bytes for the worklet: sw_preset_bytes(), kPresetBytes long.
EMSCRIPTEN_KEEPALIVE uint8_t* sw_preset_bytes() {
  encodePreset(gPreset, gBytes, sizeof(gBytes));
  return gBytes;
}

// ---- Worklet

EMSCRIPTEN_KEEPALIVE void sw_audio_init(float sampleRate) {
  static Synth synth;
  static GuitarInput input{synth};
  gSynth = &synth;
  gInput = &input;
  gSynth->prepare(sampleRate);
  gPlaying = factoryPreset(0);
  gSynth->setPreset(gPlaying);
  GuitarConfig config;  // Auto: a TriplePlay's string channels, or any keyboard
  gInput->configure(config);
  gBlockMs = 1000.0f * kBlockSize / sampleRate;
  // The board's shake dies away over about 0.3s (motion::Tracker).
  gShakeDecay = std::exp(-gBlockMs / 300.0f);
}

// Tilt, -1..1 on each axis, as the board's motion sources read it.
EMSCRIPTEN_KEEPALIVE void sw_audio_tilt(float x, float y) {
  gTiltX = x < -1.0f ? -1.0f : (x > 1.0f ? 1.0f : x);
  gTiltY = y < -1.0f ? -1.0f : (y > 1.0f ? 1.0f : y);
}

// A shake: full strength, dying away, and a restart for Shake LFOs.
EMSCRIPTEN_KEEPALIVE void sw_audio_shake() {
  gShake = 1.0f;
  ++gShakes;
}

// Somewhere for the worklet to put a preset's bytes before sw_audio_preset.
EMSCRIPTEN_KEEPALIVE uint8_t* sw_audio_buffer() { return gBytes; }

// `fresh`: a different sound, as choosing a preset is. Otherwise an edit, which notes
// already sounding take, as the board's macros do.
EMSCRIPTEN_KEEPALIVE int sw_audio_preset(int length, int fresh) {
  if (!gSynth || !decodePreset(gBytes, length, gPlaying)) return 0;
  if (fresh) {
    gSynth->setPreset(gPlaying);
  } else {
    gSynth->updatePreset(gPlaying);
  }
  return 1;
}

// A MIDI message, through the board's guitar input.
EMSCRIPTEN_KEEPALIVE void sw_audio_midi(int status, int d1, int d2) {
  if (!gInput) return;
  midi::Event e{static_cast<uint8_t>(status), static_cast<uint8_t>(d1 & 0x7F),
                static_cast<uint8_t>(d2 & 0x7F)};
  gInput->handle(e);
}

// A note on one string, for the page's keyboard. Each string is its own channel.
EMSCRIPTEN_KEEPALIVE void sw_audio_note(int string, int note, int velocity, int on) {
  if (!gSynth || string < 0 || string >= kVoices) return;
  const auto ch = static_cast<uint8_t>(string);
  if (on) {
    gSynth->noteOnString(string, ch, static_cast<uint8_t>(note), static_cast<uint8_t>(velocity));
  } else {
    gSynth->noteOff(ch, static_cast<uint8_t>(note));
  }
}

EMSCRIPTEN_KEEPALIVE void sw_audio_panic() {
  if (gSynth) gSynth->panic();
}

// Renders `frames` (a multiple of 64, at most 1024) into the returned buffer.
EMSCRIPTEN_KEEPALIVE float* sw_audio_render(int frames) {
  if (!gSynth) return gOut;
  if (frames > kMaxFrames) frames = kMaxFrames;
  for (int at = 0; at + kBlockSize <= frames; at += kBlockSize) {
    gInput->advance(gBlockMs);
    gSynth->setMotion(gTiltX, gTiltY, gShake, gShakes);
    gShake *= gShakeDecay;
    gSynth->renderBlock(gOut + at);
  }
  return gOut;
}

EMSCRIPTEN_KEEPALIVE int sw_audio_voices() { return gSynth ? gSynth->activeVoices() : 0; }

}  // extern "C"
