#pragma once
#include <cstdint>

#include "ui/mod_rows.h"
#include "ui/screen.h"
#include "ui/sd_projects.h"
#include "ui/seq_mode.h"
#include "ui/widgets.h"

namespace ui {

// All eight tracks of the current pattern, with the transport. m mutes the selected track,
// s solos it, and c copies the pattern to the next one.
class PatternsScreen : public Screen {
 public:
  explicit PatternsScreen(SeqMode& seq) : seq_(seq) {}
  const char* title() const override { return "Patterns"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;

 private:
  enum { kConfirmCopy = 1 };
  SeqMode& seq_;
};

// Copies the current pattern over another, asking first when that one has steps. Shared by
// the Patterns and Project pages.
void copyPatternTo(SeqMode& seq, int to, App& app, Screen* owner, int confirmId);
void finishCopyPatternTo(SeqMode& seq, int to, App& app);

// One track's steps, 16 at a time. Arrows move, Enter toggles a step, and the letters
// n v g p x pick what - and = change. `e` turns the keys into a piano for entering
// chords and recording.
class StepsScreen : public Screen {
 public:
  explicit StepsScreen(SeqMode& seq);
  const char* title() const override { return "Steps"; }
  bool playView() const override { return keyEntry_; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onHide(App& app) override;

  int cursor() const { return cursor_; }
  bool keyEntry() const { return keyEntry_; }

 private:
  static constexpr int kKeys = 17;
  bool onPianoKey(const KeyAction& key);
  void releaseAll();
  void moveCursor(int delta);

  SeqMode& seq_;
  int cursor_ = 0;
  StepParam param_ = StepParam::Note;
  bool keyEntry_ = false;
  int octave_ = 4;
  int16_t held_[kKeys];
};

// The selected track's four CC modulators (docs/cc-modulation.md), opened from the Track
// page: an LFO, an envelope or the board's motion, each to one CC.
class TrackModsScreen : public Screen {
 public:
  explicit TrackModsScreen(SeqMode& seq) : seq_(seq) {}
  const char* title() const override { return "Modulators"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  int modulator() const { return mod_; }

 private:
  // Then the source's rows, from mod_rows.h.
  enum Row { kMod, kNow, kChannel, kCc, kLow, kHigh, kMaxRows = 8 + kMaxSourceRows };
  int build(ListRow* rows, int* ids);
  void change(int id, int direction, bool big);
  SeqMode& seq_;
  int mod_ = 0;
  int selected_ = 0;
  int scroll_ = 0;
};

// The selected track's channel, output, length, arp and MIDI effects.
class TrackScreen : public Screen {
 public:
  explicit TrackScreen(SeqMode& seq) : seq_(seq) {}
  const char* title() const override { return "Track"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  enum Row {
    kTrack,
    kOutput,
    kChannel,
    kSound,
    kVoices,
    kLevel,
    kLength,
    kStepSize,
    kMute,
    kSolo,
    kArp,
    kArpRate,
    kArpOctaves,
    kArpGate,
    kTranspose,
    kChord,
    kScale,
    kRoot,
    kEchoRepeats,
    kEchoTime,
    kEchoDecay,
    kHumanizeTime,
    kHumanizeVelocity,
    kVelocity,
    kVelocityAmount,
    kModulators,
    kRows,
  };
  void build(ListRow* rows);
  void change(int row, int direction, bool big);
  SeqMode& seq_;
  TrackModsScreen mods_{seq_};
  int selected_ = kTrack;
  int scroll_ = 0;
};

// The eight tracks side by side: a synth track's level, and every track's mute and solo.
// A MIDI track's fader is greyed out, since its level is the gear's own.
class MixerScreen : public Screen {
 public:
  explicit MixerScreen(SeqMode& seq) : seq_(seq) {}
  const char* title() const override { return "Mixer"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  SeqMode& seq_;
};

// Tempo, swing, clock, the internal synth's preset, the pattern, and saving.
class ProjectScreen : public Screen {
 public:
  explicit ProjectScreen(SeqMode& seq) : seq_(seq) {}
  const char* title() const override { return "Project"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;
  void onText(int id, const char* text, App& app) override;

 private:
  enum Row {
    kTempo,
    kSwing,
    kClock,
    kSynthFx,
    kPattern,
    kPatternLength,
    kCopyPattern,
    kClearPattern,
    kSlot,
    kSave,
    kLoad,
    kSdSave,
    kSdOpen,
    kNew,
    kRows,
  };
  void build(ListRow* rows, App& app);
  SeqMode& seq_;
  SdProjectListScreen sdList_{seq_, "No projects in baymud/projects"};
  SdProjectSaver sdSaver_{seq_};
  int selected_ = kTempo;
  int scroll_ = 0;
  int slot_ = 1;
  int copyTo_ = -1;  // the pattern waiting for a yes to copy over it
  // Slot file sizes, read at most once a second rather than on every frame.
  int slotSizes_[kProjectSlots + 1] = {};
  uint32_t sizesReadAt_ = 0;
  bool sizesRead_ = false;
};

}  // namespace ui
