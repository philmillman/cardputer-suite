#pragma once
#include <cstdint>
#include <vector>

#include "midi/event.h"
#include "seq/project.h"
#include "seq/recorder.h"
#include "seq/sequencer.h"
#include "synth/patch.h"

namespace ui {

class GuitarSynth;

constexpr int kProjectSlots = 8;

// Projects saved to the SD card, as <name>.mud. Names are letters, numbers, spaces, - and _.
constexpr const char* kSdProjectsFolder = "/sd/baymud/projects";
constexpr const char* kSdProjectExtension = ".mud";
// LFO mode's, as <name>.lfo.
constexpr const char* kSdLfosFolder = "/sd/baymud/lfos";
constexpr const char* kSdLfoExtension = ".lfo";
// Bigger than any real project, which is a few KB; a file this size isn't one.
constexpr int kMaxSdProjectBytes = 128 * 1024;
constexpr int kSdNameLength = 24;
// Keeps the characters a project name may have, up to kSdNameLength. Returns its length.
int cleanProjectName(const char* text, char* out, int size);

// Where a track's notes go, kept in seq::Track::profile as an index into profiles(). The
// first two are built in; synth profiles from SD follow.
enum Output : uint8_t { kOutputMidi = 0, kOutputSynth = 1 };
const char* outputName(uint8_t profile);

// What the internal synth plays, for each MIDI channel some synth track uses.
struct SynthSetup {
  struct Part {
    bool used = false;  // some synth track uses the channel
    int8_t preset = -1;  // the factory preset it plays, -1 for a track's own sound
    uint8_t voices = seq::kMaxSynthVoices;
    uint8_t level = 100;  // percent
    synth::Patch patch;   // a factory preset's first patch, or a track's own sound
    synth::ModSettings mod;  // and its preset's modulation
    bool operator==(const Part& o) const;
  };
  uint8_t fxPreset = 0;  // the factory preset whose effects are used, unless they're custom
  synth::FxSettings fx;  // what's used
  Part parts[16];
  bool operator==(const SynthSetup& o) const;
};

// The parts of the board the Sequencer screens need.
class SeqBackend {
 public:
  virtual ~SeqBackend() = default;
  // Guards the project and sequencer against the sequencer task. Must be recursive.
  virtual void lock() = 0;
  virtual void unlock() = 0;
  virtual uint64_t nowMicros() = 0;
  // The internal synth's sounds, sent whenever a synth track's sound or channel changes.
  virtual void setSynth(const SynthSetup& setup) = 0;
  // Project files. Slot 0 is the working copy kept across restarts; 1 to kProjectSlots
  // are the save slots.
  virtual int fileSize(int slot) = 0;  // -1 when there's no file
  virtual bool writeFile(int slot, const uint8_t* data, int size) = 0;
  virtual int readFile(int slot, uint8_t* out, int capacity) = 0;

  // The mode's projects on the SD card, by name, in kSdProjectsFolder or kSdLfosFolder, so they
  // can be shared and backed up. Without a card these fail, as they do here for a backend with no SD.
  struct SdName {
    char text[kSdNameLength + 1] = "";
  };
  // The names in name order, up to `max`. -1 when there's no card.
  virtual int listSdProjects(SdName* out, int max) {
    (void)out;
    (void)max;
    return -1;
  }
  virtual int sdProjectSize(const char* name) {
    (void)name;
    return -1;
  }
  virtual bool writeSdProject(const char* name, const uint8_t* data, int size) {
    (void)name;
    (void)data;
    (void)size;
    return false;
  }
  virtual int readSdProject(const char* name, uint8_t* out, int capacity) {
    (void)name;
    (void)out;
    (void)capacity;
    return -1;
  }
};

// A mode that keeps projects on the SD card, for the screens both modes share
// (ui/sd_projects.h).
class SdProjectOwner {
 public:
  virtual ~SdProjectOwner() = default;
  virtual SeqBackend& backend() = 0;
  // To and from the SD card, by name. Loading checks the whole file first.
  virtual bool saveSd(const char* name) = 0;
  virtual bool loadSd(const char* name) = 0;
  // The name last saved or opened on the SD card, offered when saving again.
  virtual const char* sdName() const = 0;
  // Something to say about the project just opened, instead of its name. False for nothing.
  virtual bool openedNote(char* out, int size) const {
    (void)out;
    (void)size;
    return false;
  }
};

enum class StepParam : uint8_t { Note, Velocity, Gate, Probability, Ratchet };

// Sequencer mode's state and editing. Everything that touches the project or sequencer
// must hold a Lock, since the sequencer task uses them too. The lock is recursive, so a
// screen can hold it while calling these.
class SeqMode : public SdProjectOwner {
 public:
  class Lock {
   public:
    explicit Lock(SeqMode& mode) : backend_(mode.backend_) { backend_.lock(); }
    ~Lock() { backend_.unlock(); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

   private:
    SeqBackend& backend_;
  };

  SeqMode(seq::Project& project, seq::Sequencer& sequencer, SeqBackend& backend);

  seq::Project& project() { return project_; }
  const seq::Project& project() const { return project_; }
  seq::Sequencer& sequencer() { return sequencer_; }
  SeqBackend& backend() override { return backend_; }

  // Loads the working copy, or starts a new project. Call once at start-up.
  void begin();

  // ---- Selection
  int track() const { return track_; }
  void setTrack(int track);
  int pattern() const { return sequencer_.currentPattern(); }
  int length() const { return project_.lengths[pattern()][track_]; }

  // ---- Transport
  void togglePlay();
  bool playing() const { return sequencer_.playing(); }
  void tap();
  void setBpm(int hundredths);
  void setExternalClock(bool external);
  void queuePattern(int pattern);
  // Swing, from 50 (straight) to 75.
  void setSwing(int percent);

  // ---- Mute and solo. While any track is soloed, only soloed tracks play.
  void toggleMute(int track);
  void toggleSolo(int track);
  bool anySolo() const;

  // ---- Editing the selected track in the current pattern
  const seq::Step* step(int index) const;
  // An empty step gets the track's entry note; a step with notes is cleared.
  void toggleStep(int index);
  void toggleNote(int index, uint8_t note);
  void clearStep(int index);
  void changeStep(int index, StepParam param, int delta);
  void clearPattern();
  // Replaces pattern `to` with a copy of the current one. False when there's no room for
  // its steps.
  bool copyPatternTo(int to);
  // True when the pattern has no steps.
  bool patternEmpty(int pattern);
  // The factory preset whose effects the internal synth uses.
  void setInternalPreset(int index);

  // ---- Synth sounds
  // Where the user presets come from, so tracks and Synth FX can copy them. Without one,
  // only the factory presets are offered.
  void setSoundLibrary(const GuitarSynth* library) { library_ = library; }
  // Moves a track's sound, or the Synth FX, through the factory presets and then the user
  // presets. Picking a user preset copies its sound (macros applied) into the project.
  void stepTrackSound(int track, int direction);
  void stepSynthFx(int direction);
  // "Tidal Strings", or a user preset's name.
  const char* trackSoundName(int track) const;
  const char* synthFxName() const;
  // Sends the synth sounds to the board again. Call after changing a track's output,
  // channel or synth sound.
  void applySynth();
  // About 2KB, so filled in place.
  void synthSetup(SynthSetup& out) const;
  // The track whose synth sound `track`'s channel plays: itself, or a lower synth track on
  // the same channel. -1 when the track doesn't play the synth.
  int synthSoundTrack(int track) const;
  uint8_t entryNote() const { return entryNote_[track_]; }
  // For screens that change project fields directly.
  void edited() { dirty_ = true; }

  // ---- Live notes
  // A note-on or note-off from MIDI or the keys. It plays through the selected track,
  // and is written into it while recording and playing.
  void liveInput(const midi::Event& e);
  bool recording() const { return recording_; }
  void setRecording(bool on);

  // ---- Output
  // A channel some track sends to the internal synth.
  bool channelInternal(uint8_t channel) const;

  // ---- Files
  bool takeDirty();
  int slotSize(int slot) { return backend_.fileSize(slot); }
  bool saveSlot(int slot);
  bool loadSlot(int slot);
  bool saveSd(const char* name) override;
  bool loadSd(const char* name) override;
  const char* sdName() const override { return sdName_; }
  void newProject();

 private:
  // Position of the current sound among factory then user presets, -1 for a custom one
  // that isn't (or is no longer) a user preset. Steps to `direction` from there.
  int soundPosition(bool custom, uint8_t factory, const char* name) const;
  int soundCount() const;
  // Fills the factory index, or the user slot, for a position.
  bool userAt(int position, int& slot) const;
  void applyProject();
  void encodeProject(std::vector<uint8_t>& out);
  // Replaces the project with a checked encoding.
  bool loadBytes(const std::vector<uint8_t>& bytes);

  seq::Project& project_;
  const GuitarSynth* library_ = nullptr;
  seq::Sequencer& sequencer_;
  SeqBackend& backend_;
  seq::Recorder recorder_;
  int track_ = 0;
  bool recording_ = false;
  bool dirty_ = false;
  uint8_t entryNote_[seq::kTracks];
  char sdName_[kSdNameLength + 1] = "";
};

// "1/16", "1/8T" and so on, for a length in ticks at 96 per quarter note.
void formatDivision(int ticks, char* out, int size);
// The step sizes the UI offers, shortest first.
constexpr int kDivisionCount = 8;
int divisionTicks(int index);
int divisionIndex(int ticks);

}  // namespace ui
