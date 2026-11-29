#pragma once
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "ui/guitar_synth.h"

// Stands in for the audio engine in the renderer and tests: records what the UI asks for,
// and reports whatever strings and monitor state a test sets.
class FakeSynth : public ui::SynthBackend {
 public:
  struct Note {
    uint8_t note;
    bool on;
  };

  void loadSound(const synth::Preset& preset, const synth::Macros& macros, bool fresh) override {
    lastPreset = preset;
    lastMacros = macros;
    lastFresh = fresh;
    ++loads;
  }
  void configureGuitar(const synth::GuitarConfig& config) override {
    guitar = config;
    ++configures;
  }
  void playNote(uint8_t note, bool on) override { notes.push_back({note, on}); }
  void readStrings(ui::StringView* out) override {
    for (int i = 0; i < synth::kVoices; ++i) out[i] = strings[i];
  }
  void readMonitor(synth::InputMonitor& out) override { out = monitor; }
  Motion motion() override { return motionNow; }
  void levelMotion() override { ++levels; }

  // The SD card's preset folder, by name.
  int listSdPresets(SdPresetName* out, int max) override {
    if (!card) return -1;
    int n = 0;
    for (const auto& [name, text] : sdPresets) {  // std::map keeps them in order
      if (n == max) break;
      if (out) std::snprintf(out[n].text, sizeof(out[n].text), "%s", name.c_str());
      ++n;
    }
    return n;
  }
  int sdPresetSize(const char* name) override {
    auto it = sdPresets.find(name);
    return card && it != sdPresets.end() ? static_cast<int>(it->second.size()) : -1;
  }
  int readSdPreset(const char* name, char* out, int capacity) override {
    auto it = sdPresets.find(name);
    if (!card || it == sdPresets.end()) return -1;
    const int n = std::min(capacity, static_cast<int>(it->second.size()));
    std::memcpy(out, it->second.data(), static_cast<size_t>(n));
    return n;
  }
  bool writeSdPreset(const char* name, const char* text, int size) override {
    if (!card) return false;
    sdPresets[name] = std::string(text, static_cast<size_t>(size));
    return true;
  }

  // A chord ringing, with a bend on one string and one string letting go.
  void strum() {
    const uint8_t notes[] = {40, 47, 52, 56, 59, 64};
    const uint8_t levels[] = {200, 180, 230, 140, 90, 60};
    for (int i = 0; i < synth::kVoices; ++i) {
      strings[i] = {true, i != 5, notes[i], levels[i], 0.0f};
    }
    strings[3].bend = 1.5f;
    monitor.monoDetected = true;
    for (int ch = 0; ch < 6; ++ch) {
      monitor.noteOns[ch] = 10 + ch;
      monitor.lastNote[ch] = notes[ch];
    }
  }

  synth::Preset lastPreset;
  synth::Macros lastMacros;
  bool lastFresh = false;
  int loads = 0;
  synth::GuitarConfig guitar;
  int configures = 0;
  std::vector<Note> notes;
  ui::StringView strings[synth::kVoices];
  synth::InputMonitor monitor;
  Motion motionNow;
  int levels = 0;
  bool card = true;
  std::map<std::string, std::string> sdPresets;
};
