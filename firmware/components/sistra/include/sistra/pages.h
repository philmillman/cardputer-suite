#pragma once
#include <cstdint>

#include "sistra/studio.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace sistra {

// Page numbers, for jumping between them.
enum PageIndex { kPatternsPage, kStepsPage, kSoundPage, kSamplesPage, kRecordPage, kMixerPage,
                 kProjectPage, kSystemPage };

// The keyboard as sixteen pads: 1-8 play tracks 1-8 and q-i tracks 9-16. Enter switches
// recording onto steps; space starts and stops.
class PadsScreen : public ui::Screen {
 public:
  explicit PadsScreen(Studio& studio) : studio_(studio) {}
  const char* title() const override { return "Pads"; }
  bool playView() const override { return true; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onHide(ui::App& app) override;
  // Which track a key plays, or -1.
  static int padFor(char key);

 private:
  Studio& studio_;
  bool held_[kTracks] = {};
};

// All sixteen tracks: what's on, where each one is, mute and solo. Up and down pick a
// track, left and right jump eight; Enter opens its steps; - and = change pattern at the
// end of this one.
class PatternsScreen : public ui::Screen {
 public:
  PatternsScreen(Studio& studio, PadsScreen& pads) : studio_(studio), pads_(pads) {}
  const char* title() const override { return "Patterns"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

 private:
  Studio& studio_;
  PadsScreen& pads_;
  uint32_t seenHits_[kTracks] = {};
  uint32_t flashUntil_[kTracks] = {};
};

// One track's steps, sixteen at a time. Enter switches a step on or off, and - and =
// change the chosen setting of the step under the cursor: v velocity, g length,
// c chance, x ratchet, n nudge, or with l a lock (l again picks the next one, d clears
// it). k sets the track's length and z its step size. [ and ] change track.
class StepsScreen : public ui::Screen {
 public:
  StepsScreen(Studio& studio, PadsScreen& pads) : studio_(studio), pads_(pads) {}
  const char* title() const override { return "Steps"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

  enum class Mode : uint8_t { Field, Lock, Length, Speed };
  int cursor() const { return cursor_; }

 private:
  Studio& studio_;
  PadsScreen& pads_;
  int cursor_ = 0;
  Mode mode_ = Mode::Field;
  Studio::Field field_ = Studio::Field::Velocity;
  Param lock_ = Param::Cutoff;
};

// How the selected track sounds: its sample drawn with its start, end and loop, and
// every setting in a list. `a` plays it; Enter on the sample row opens Samples.
//
// On Start, End and Loop from, - and = move 5ms, with Shift 1/64 of the sample and with Fn
// 1/8; 0 to 9 jump to 0% to 90%. z zooms the waveform in around the marker, x4, x16 and x64,
// then back to the whole sample; the zoom stays as you move between the three, and every
// view has the whole sample's height scale.
// Crop writes just the part between Start and End to a new sample and puts it on the track.
class SoundScreen : public ui::Screen {
 public:
  explicit SoundScreen(Studio& studio) : studio_(studio) {}
  const char* title() const override { return "Sound"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onHide(ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;

  int zoom() const { return zoom_; }

  enum Row {
    kSample, kPitch, kFine, kStart, kEnd, kCrop, kLoop, kLoopStart, kReverse, kGate, kAttack, kDecay,
    kSustain, kRelease, kFilter, kCutoff, kResonance, kLevel, kDelay, kReverb, kChoke, kVoices,
    kNote,
    // Modulation (sistra/mod.h).
    kLfoTarget, kLfoShape, kLfoRate, kLfoTrigger, kLfoDepth, kFenvAmount, kFenvDecay, kVelCutoff,
    kTiltXTarget, kTiltXDepth, kTiltYTarget, kTiltYDepth,
    kRowCount,
  };

 private:
  void build(ui::ListRow* rows);
  void change(int row, int direction, const ui::KeyAction& key);
  // Start, End or Loop from straight to `tenths` of the way.
  void jump(int row, int tenths);
  // How far one press moves a marker, in 1/65536 of the sample.
  int markerStep(const ui::KeyAction& key) const;
  bool editingMarker() const {
    return selected_ == kStart || selected_ == kEnd || selected_ == kLoopStart;
  }
  void drawWave(ui::Canvas& canvas, const ui::Rect& r);

  Studio& studio_;
  int selected_ = kSample;
  int scroll_ = 0;
  bool auditioning_ = false;
  // The waveform, worked out again only when the sample changes.
  const void* waveOf_ = nullptr;  // the sample's frames or blocks
  uint32_t waveFrames_ = 0;
  int wavePeak_ = 1;
  int zoom_ = 0;  // 0 is the whole sample; 1, 2, 3 are x4, x16, x64
  uint8_t wave_[232] = {};
};

// Levels, mutes and solos for all sixteen tracks along the top, and the delay, reverb and
// master below.
class MixerScreen : public ui::Screen {
 public:
  explicit MixerScreen(Studio& studio) : studio_(studio) {}
  const char* title() const override { return "Mixer"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

  enum Row { kFaders, kMaster, kDelayTime, kFeedback, kTone, kDelayReturn, kSize, kDecay,
             kDamping, kReverbReturn, kDrive, kGrit, kRowCount };

 private:
  void build(ui::ListRow* rows);
  Studio& studio_;
  int selected_ = kFaders;
  int scroll_ = 0;
};

// The saved projects in /sistra/projects. Enter opens one.
class ProjectListScreen : public ui::Screen {
 public:
  static constexpr int kMax = 48;
  explicit ProjectListScreen(Studio& studio) : studio_(studio) {}
  const char* title() const override { return "Open"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void refresh();

 private:
  Studio& studio_;
  FileInfo files_[kMax];
  int count_ = -1;
  int selected_ = 0;
  int scroll_ = 0;
};

// Tempo, swing, clock and MIDI, the chain, and saving and opening.
class ProjectScreen : public ui::Screen {
 public:
  explicit ProjectScreen(Studio& studio) : studio_(studio), list_(studio) {}
  const char* title() const override { return "Project"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;
  void onText(int id, const char* text, ui::App& app) override;

  enum Row { kName, kTempo, kSwing, kClock, kChannel, kPattern, kChain, kCopy, kClear, kSave,
             kSaveAs, kOpen, kNew, kShakeTrack, kShakeRepeats, kRowCount };

 private:
  void build(ui::ListRow* rows);
  Studio& studio_;
  ProjectListScreen list_;
  int selected_ = kTempo;
  int scroll_ = 0;
};

// The play state, pattern and tempo, along the top of the Patterns and Steps pages.
void drawTransport(ui::Canvas& canvas, const ui::Rect& body, const Studio& studio);
// "kick" from a track, cut to `chars`.
void shortName(const Studio& studio, int track, char* out, int chars);

}  // namespace sistra
