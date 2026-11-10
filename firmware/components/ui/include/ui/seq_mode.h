#pragma once
#include <cstdint>

#include "midi/event.h"
#include "seq/project.h"
#include "seq/recorder.h"
#include "seq/sequencer.h"

namespace ui {

constexpr int kProjectSlots = 8;

// Where a track's notes go, kept in seq::Track::profile as an index into profiles(). The
// first two are built in; synth profiles from SD follow.
enum Output : uint8_t { kOutputMidi = 0, kOutputSynth = 1 };
const char* outputName(uint8_t profile);

// The parts of the board the Sequencer screens need.
class SeqBackend {
 public:
  virtual ~SeqBackend() = default;
  // Guards the project and sequencer against the sequencer task. Must be recursive.
  virtual void lock() = 0;
  virtual void unlock() = 0;
  virtual uint64_t nowMicros() = 0;
  // The factory preset the internal synth plays.
  virtual void setInternalPreset(uint8_t index) = 0;
  // Project files. Slot 0 is the working copy kept across restarts; 1 to kProjectSlots
  // are the save slots.
  virtual int fileSize(int slot) = 0;  // -1 when there's no file
  virtual bool writeFile(int slot, const uint8_t* data, int size) = 0;
  virtual int readFile(int slot, uint8_t* out, int capacity) = 0;
};

enum class StepParam : uint8_t { Note, Velocity, Gate, Probability, Ratchet };

// Sequencer mode's state and editing. Everything that touches the project or sequencer
// must hold a Lock, since the sequencer task uses them too. The lock is recursive, so a
// screen can hold it while calling these.
class SeqMode {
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
  SeqBackend& backend() { return backend_; }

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

  // ---- Editing the selected track in the current pattern
  const seq::Step* step(int index) const;
  // An empty step gets the track's entry note; a step with notes is cleared.
  void toggleStep(int index);
  void toggleNote(int index, uint8_t note);
  void clearStep(int index);
  void changeStep(int index, StepParam param, int delta);
  void clearPattern();
  void setInternalPreset(int index);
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
  void newProject();

 private:
  void applyProject();

  seq::Project& project_;
  seq::Sequencer& sequencer_;
  SeqBackend& backend_;
  seq::Recorder recorder_;
  int track_ = 0;
  bool recording_ = false;
  bool dirty_ = false;
  uint8_t entryNote_[seq::kTracks];
};

// "1/16", "1/8T" and so on, for a length in ticks at 96 per quarter note.
void formatDivision(int ticks, char* out, int size);
// The step sizes the UI offers, shortest first.
constexpr int kDivisionCount = 8;
int divisionTicks(int index);
int divisionIndex(int ticks);

}  // namespace ui
