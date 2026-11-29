#pragma once
#include <cstdint>

#include "ui/guitar_synth.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace ui {

// The presets on the SD card, made in the web preset editor or exported here. Enter
// imports one as a user preset and plays it.
class SdPresetListScreen : public Screen {
 public:
  static constexpr int kMax = 48;
  explicit SdPresetListScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "SD presets"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void refresh();

 private:
  GuitarSynth& synth_;
  SynthBackend::SdPresetName names_[kMax];
  int count_ = -1;  // -1: no card
  int selected_ = 0;
  int scroll_ = 0;
};

// What an SD card import or export came to, as a toast.
void toastSdResult(GuitarSynth::SdResult result, App& app);

// Every preset, factory then user, to pick from, and importing from the SD card.
class PresetListScreen : public Screen {
 public:
  explicit PresetListScreen(GuitarSynth& synth) : synth_(synth), sdList_(synth) {}
  const char* title() const override { return "Presets"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void reset();

 private:
  static constexpr int kMaxRows = 16 + kUserPresets + 1;
  static constexpr int kImportId = 200;
  int build(ListRow* rows, int* ids) const;
  GuitarSynth& synth_;
  SdPresetListScreen sdList_;
  int selected_ = 0;
  int scroll_ = 0;
};

// The home page while playing: the preset, and a meter for each string.
class PerformScreen : public Screen {
 public:
  explicit PerformScreen(GuitarSynth& synth) : synth_(synth), list_(synth) {}
  const char* title() const override { return "Perform"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  GuitarSynth& synth_;
  PresetListScreen list_;
};

// The macros and effects, and saving the result as a user preset.
class SoundScreen : public Screen {
 public:
  explicit SoundScreen(GuitarSynth& synth) : synth_(synth), sdList_(synth) {}
  const char* title() const override { return "Sound"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;
  void onText(int id, const char* text, App& app) override;

 private:
  enum Command { kNone, kSave, kSaveNew, kRevert, kDelete, kImport, kExport };
  static constexpr int kMaxRows = 1 + 12 + 6;
  int build(ListRow* rows, int* commands) const;
  GuitarSynth& synth_;
  SdPresetListScreen sdList_;
  char pendingName_[kPresetNameLength + 1] = "";  // waiting on an overwrite confirm
  int selected_ = 1;
  int scroll_ = 0;
};

// A modulation setting's value as the Mod page shows it, and the next one up or down.
void formatModParam(synth::Param p, float value, char* out, int size);
float stepModParam(synth::Param p, float value, int direction, bool big);

// The sound's modulation: its two LFOs and four routes, and the board's tilt to try them
// with. Edits are part of the sound, saved with it as the macros are.
class ModScreen : public Screen {
 public:
  explicit ModScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "Mod"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

  // Rows 0 and 1 are the tilt and shake meters; the rest are the modulation settings in
  // table order.
  static constexpr int kMeterRows = 2;
  static constexpr int kRows = kMeterRows + synth::kModParams;

 private:
  void build(ListRow* rows);
  GuitarSynth& synth_;
  int selected_ = kMeterRows;
  int scroll_ = 0;
};

// The TriplePlay settings in synth::GuitarConfig.
class GuitarSetupScreen : public Screen {
 public:
  explicit GuitarSetupScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "Guitar"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  enum Row { kMode, kDetected, kBaseChannel, kOrder, kBend, kGate, kHoldoff, kRejected, kRows };
  void build(ListRow* rows) const;
  GuitarSynth& synth_;
  int selected_ = kMode;
  int scroll_ = 0;
};

// Program change on or off, and a CC for each macro.
class LearnScreen : public Screen {
 public:
  explicit LearnScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "MIDI learn"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onHide(App& app) override;

 private:
  static constexpr int kRows = 1 + 12;
  void build(ListRow* rows, uint32_t nowMs) const;
  GuitarSynth& synth_;
  int selected_ = 0;
  int scroll_ = 0;
};

// Incoming MIDI: a log of events, and what each channel last played.
class MonitorScreen : public Screen {
 public:
  explicit MonitorScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "Monitor"; }
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  GuitarSynth& synth_;
};

// The keyboard plays the synth, from `a` as C.
class KeysScreen : public Screen {
 public:
  explicit KeysScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "Keys"; }
  bool playView() const override { return true; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onHide(App& app) override;

  int octave() const { return octave_; }

 private:
  static constexpr int kKeys = 17;
  void releaseAll();
  GuitarSynth& synth_;
  int octave_ = 4;
  int16_t held_[kKeys];  // the note each key is holding, or -1
  bool heldInit_ = false;
};

// Formats one MIDI event for the monitor, e.g. "2 On  E4 100".
void describeEvent(const midi::Event& e, char* out, int size);

}  // namespace ui
