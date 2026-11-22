#pragma once
#include <cstdint>

#include "ui/screen.h"
#include "ui/seq_mode.h"
#include "ui/widgets.h"

namespace ui {

// All eight tracks of the current pattern, with the transport.
class PatternsScreen : public Screen {
 public:
  explicit PatternsScreen(SeqMode& seq) : seq_(seq) {}
  const char* title() const override { return "Patterns"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  SeqMode& seq_;
};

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
    kRows,
  };
  void build(ListRow* rows);
  void change(int row, int direction, bool big);
  SeqMode& seq_;
  int selected_ = kTrack;
  int scroll_ = 0;
};

// Tempo, clock, the internal synth's preset, the pattern, and saving.
// The projects saved on the SD card. Enter opens one, after a confirm.
class SdProjectListScreen : public Screen {
 public:
  static constexpr int kMax = 48;
  explicit SdProjectListScreen(SeqMode& seq) : seq_(seq) {}
  const char* title() const override { return "SD card"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;
  void refresh();

 private:
  SeqMode& seq_;
  SeqBackend::SdName names_[kMax];
  int count_ = -1;  // -1: no card
  int selected_ = 0;
  int scroll_ = 0;
};

class ProjectScreen : public Screen {
 public:
  explicit ProjectScreen(SeqMode& seq) : seq_(seq), sdList_(seq) {}
  const char* title() const override { return "Project"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;
  void onText(int id, const char* text, App& app) override;

 private:
  enum Row {
    kTempo,
    kClock,
    kSynthFx,
    kPattern,
    kPatternLength,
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
  SdProjectListScreen sdList_;
  char pendingName_[kSdNameLength + 1] = "";  // waiting on an overwrite confirm
  int selected_ = kTempo;
  int scroll_ = 0;
  int slot_ = 1;
  // Slot file sizes, read at most once a second rather than on every frame.
  int slotSizes_[kProjectSlots + 1] = {};
  uint32_t sizesReadAt_ = 0;
  bool sizesRead_ = false;
};

}  // namespace ui
