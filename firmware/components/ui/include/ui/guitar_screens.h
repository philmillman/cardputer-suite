#pragma once
#include <cstdint>

#include "ui/guitar_synth.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace ui {

// Every preset, factory then user, to pick from.
class PresetListScreen : public Screen {
 public:
  explicit PresetListScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "Presets"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void reset();

 private:
  static constexpr int kMaxRows = 16 + kUserPresets;
  int build(ListRow* rows, int* ids) const;
  GuitarSynth& synth_;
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
  explicit SoundScreen(GuitarSynth& synth) : synth_(synth) {}
  const char* title() const override { return "Sound"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;
  void onText(int id, const char* text, App& app) override;

 private:
  enum Command { kNone, kSave, kSaveNew, kRevert, kDelete };
  static constexpr int kMaxRows = 1 + 12 + 4;
  int build(ListRow* rows, int* commands) const;
  GuitarSynth& synth_;
  int selected_ = 1;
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
