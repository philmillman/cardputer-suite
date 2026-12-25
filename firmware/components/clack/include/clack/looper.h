#pragma once
#include <atomic>
#include <cstdint>

#include "clack/audio.h"
#include "clack/engine.h"
#include "clack/kits.h"
#include "clack/params.h"
#include "clack/samples.h"
#include "midi/event.h"
#include "midi/spsc_queue.h"

namespace clack {

// What's played on the keys, sent to the audio task through a queue.
struct Command {
  enum Type : uint8_t {
    PadOn,      // `index` is the pad, `value` the velocity
    PadOff,
    RollOn,     // the pad repeats while it's held; `value` is a Roll
    Tap,        // a loop's key: arm, close and play, overdub, play
    Select,     // makes the loop the one the pads play, and nothing else
    Undo,       // the selected loop's last pass, or its clearing
    Clear,      // the selected loop
    PlayStop,
    TapTempo,
    PunchOn,    // `index` is a Punch
    PunchOff,
    Panic,
  };
  Type type = PadOn;
  uint8_t index = 0;
  uint8_t value = 0;
  uint32_t micros = 0;  // when it happened, for whoever works out how late it is
};
enum class Roll : uint8_t { Eighths, Sixteenths, ThirtySeconds };

constexpr uint8_t kPlainVelocity = 92;
constexpr uint8_t kAccentVelocity = 127;

enum class LoopState : uint8_t { Empty, Armed, Recording, Playing, Overdub };

// Records what's played into eight loops and plays them back, run by the audio task once a
// block before the engine renders.
//
// Loops hold hits, not sound: which pad, when, for how long and how hard. So a loop's kit,
// effects and speed can change after it's recorded. Time is in ticks, 960 to a beat, and
// the audio task keeps it to a tiny fraction of one, so loops of any lengths stay together.
//
// The first loop closed sets the tempo, unless that's set by hand or by MIDI clock.
//
// Only the audio task calls anything but the readers under "For the screens". The song
// calls need it paused.
class Looper {
 public:
  static constexpr int kMaxHits = 2048;
  static constexpr int kMaxTicks = 64 * kTicksPerBeat;
  static constexpr int kMarks = 64;

  Looper(const SampleBank& bank, Engine& engine, Params& params)
      : bank_(bank), engine_(engine), params_(params) {}

  // `late` is how many frames before the next block starts the player heard it happen, so a
  // hit lands in the loop where it was played, not where it was noticed.
  void command(const Command& c, int late);
  void midi(const midi::Event& e, int late);
  // The board's motion before each block: tilt -1..1, and a count of shakes.
  void setMotion(float tilt, uint32_t shakes);
  // Plays the next block into the engine.
  void process();

  // MIDI to send, in order. Read from one other task.
  bool takeMidi(midi::Event& e) { return midiOut_.pop(e); }

  // ---- The song, with the audio task paused ----
  // Stops everything, closing any recording. The rest of what's here leaves it stopped.
  void halt();
  void newSong();
  // The song as bytes; counts them when `out` is null.
  int encode(uint8_t* out) const;
  // Checks all of it first, and changes nothing if it isn't right.
  bool decode(const uint8_t* data, int size);

  // ---- For the screens, from any task ----
  LoopState state(int loop) const {
    return static_cast<LoopState>(shown_[loop].state.load(std::memory_order_relaxed));
  }
  // Where a loop is in its turn, 0..1.
  float phase(int loop) const {
    return static_cast<float>(shown_[loop].phase.load(std::memory_order_relaxed)) * (1.0f / 65536.0f);
  }
  // Its length in ticks, or how long it's been recording.
  int length(int loop) const { return static_cast<int>(shown_[loop].length.load(std::memory_order_relaxed)); }
  // Which 64ths of its turn have hits in them.
  uint64_t marks(int loop) const {
    return static_cast<uint64_t>(shown_[loop].marksHigh.load(std::memory_order_relaxed)) << 32 |
           shown_[loop].marksLow.load(std::memory_order_relaxed);
  }
  // Goes up with every hit heard on it, live or looped.
  uint32_t strikes(int loop) const { return shown_[loop].strikes.load(std::memory_order_relaxed); }
  int selected() const { return selected_.load(std::memory_order_relaxed); }
  bool playing() const { return shownPlaying_.load(std::memory_order_relaxed); }
  // Whether there's a tempo: a loop's been closed, or it's set some other way.
  bool hasTempo() const { return shownTempo_.load(std::memory_order_relaxed); }
  // The beat of the bar, from 0.
  int beat() const { return shownBeat_.load(std::memory_order_relaxed); }
  int hitCount() const { return shownHits_.load(std::memory_order_relaxed); }
  Punch punch() const { return static_cast<Punch>(shownPunch_.load(std::memory_order_relaxed)); }
  // Goes up with every change worth saving that isn't a setting.
  uint32_t edits() const { return edits_.load(std::memory_order_relaxed); }

 private:
  // Ticks in 32.32 fixed point.
  using Time = int64_t;

  struct Hit {
    uint16_t position;  // ticks from the loop's start
    uint16_t held;      // ticks until the key came up; 0 while it's still down
    uint16_t pass;      // which time round it was played, for undo
    uint8_t pad;
    int8_t semitones;
    uint8_t velocity;
    uint8_t flags;      // the loop, and the bits below
  };
  static constexpr uint8_t kLoopBits = 0x07;
  static constexpr uint8_t kCleared = 0x08;  // out of the loop, but undo can bring it back
  static constexpr uint8_t kFresh = 0x10;    // already heard as it was played, so not again yet

  struct Loop {
    LoopState state = LoopState::Empty;
    int length = 0;       // ticks
    Time origin = 0;      // when it was at its start
    Time began = 0;       // when recording did
    Time playedTo = 0;    // it's been played up to here
    uint16_t pass = 0;
    bool passUsed = false;
    bool cleared = false;
    bool marksDue = true;
  };

  // What one sounding hit chose, so its release matches.
  struct Struck {
    uint8_t sound = 0;
    uint8_t take = 0;
    uint8_t note = 0;
    float speed = 1.0f;
    float gain = 0.0f;
  };

  // A key that's down.
  struct Live {
    bool down = false;
    bool rolling = false;
    Roll roll = Roll::Eighths;
    uint8_t loop = 0;
    uint8_t velocity = 0;
    int8_t semitones = 0;
    uint8_t pad = 0;       // what it plays, which pitched pads change
    Struck struck;
    int hit = -1;          // what it recorded
    Time at = 0;
    Time nextRoll = 0;
  };

  // A release waiting for its time.
  struct Tail {
    int frames = -1;
    uint8_t loop = 0;
    Struck struck;
  };
  static constexpr int kTails = 48;

  static Time floorMod(Time a, Time b) {
    const Time m = a % b;
    return m < 0 ? m + b : m;
  }
  static Time ticks(int64_t t) { return t << 32; }
  static int roundTicks(Time t) { return static_cast<int>((t + (Time{1} << 31)) >> 32); }

  static int loopOf(const Hit& h) { return h.flags & kLoopBits; }
  bool inLoop(const Hit& h, int loop) const { return (h.flags & (kLoopBits | kCleared)) == loop; }

  bool anyLoops() const;
  bool tempoFree() const;
  void readParams();
  void setRate();
  Time heardAt(int late) const { return now_ - static_cast<Time>(late) * rate_; }

  void tap(int loop, Time at);
  void arm(int loop);
  void startRecording(int loop, Time at);
  void closeLoop(int loop, Time at);
  void closeFirst(int loop, Time at);
  void finishLoop(int loop, Time at);
  int lockedLength(int raw) const;
  Time lockedOrigin(Time began, int length) const;
  void play();
  void stop();
  void undo(int loop);
  void clearLoop(int loop);
  void purge(int loop);
  void removeHit(int index);
  void emptied(int loop);

  void padOn(int pad, uint8_t velocity, Time at, bool roll, Roll rate);
  void padOff(int pad, Time at);
  void releaseAll();
  // Puts a hit in the live key's loop, if it's recording, and returns where, or -1.
  int record(const Live& live, Time at);
  Struck strike(int loop, int pad, int semitones, uint8_t velocity, int offset);
  void letGo(int loop, const Struck& s, int offset);
  void addTail(int loop, const Struck& s, int frames);
  void shake();

  // How far a loop goes before it repeats: its length, or there and back.
  Time span(int loop) const;
  // How far its playing has come by `at`, at its own speed, from its origin.
  Time travelled(int loop, Time at) const;
  // When in its span a position is played, on the way there or the way back.
  Time timeOf(int loop, int position, bool back) const;
  // Which position it's playing at `at`.
  int positionAt(int loop, Time at) const;
  // Moves a hit to the nearest `step`.
  void snap(int loop, Hit& h, int step) const;
  // Marks a hit that was just heard live but whose place the loop is about to reach.
  void markIfAhead(int loop, Hit& h, int within) const;
  Time nextStep(Time at, int step) const;

  void playLoops(Time end);
  void playRolls(Time end);
  void playTails();
  void playClock(Time end);
  void sendNote(int loop, int note, int velocity);
  void publish();
  void updateMarks(int loop);

  const SampleBank& bank_;
  Engine& engine_;
  Params& params_;

  Hit hits_[kMaxHits];
  int hitCount_ = 0;
  Loop loops_[kLoops];
  Live live_[kPads];
  Tail tails_[kTails];
  uint8_t lastPad_[kLoops] = {10, 10, 10, 10, 10, 10, 10, 10};
  uint8_t lastTake_[kSoundCount] = {};

  Time now_ = 0;         // at the start of the next block
  Time rate_ = 0;        // a frame's worth
  bool playing_ = false;
  bool provisional_ = false;  // the first loop is recording, before there's a tempo
  int base_ = 0;         // the first loop's length, which the others fit
  Time baseOrigin_ = 0;
  uint16_t passes_ = 0;
  uint32_t random_ = 0x7E57C1ACu;
  uint32_t seen_ = 0;    // the settings' version
  bool metronome_ = false;
  bool resume_ = false;  // it was playing when its last loop was cleared

  Punch punch_ = Punch::None;
  float tilt_ = 0.0f;
  bool tilting_ = false;
  uint32_t shakes_ = 0;
  bool shakesKnown_ = false;
  int diceLeft_ = 0;
  Time diceAt_ = 0;
  int stutterLeft_ = 0;

  int64_t frame_ = 0;
  int64_t lastTap_ = -1000000;
  int64_t firstTap_ = 0;
  int taps_ = 0;

  // Following MIDI clock.
  bool startOnClock_ = false;
  bool synced_ = false;
  Time clockAt_ = 0;     // where the last clock should have fallen
  int64_t lastClock_ = -1;
  float clockFrames_ = 0.0f;  // from one to the next, smoothed
  float clockSlip_ = 0.0f;    // how much later than it came the last one was due, smoothed
  int clocksSeen_ = 0;        // since it started finding the tempo
  bool clockOdd_ = false;     // the last one was nowhere near when it was due
  Time bend_ = 0;        // added to the rate to close the gap

  midi::SpscQueue<midi::Event, 128> midiOut_;

  struct Shown {
    std::atomic<uint8_t> state{0};
    std::atomic<uint16_t> phase{0};
    std::atomic<uint32_t> length{0};
    std::atomic<uint32_t> marksLow{0};
    std::atomic<uint32_t> marksHigh{0};
    std::atomic<uint32_t> strikes{0};
  };
  Shown shown_[kLoops];
  std::atomic<int> selected_{0};
  std::atomic<bool> shownPlaying_{false};
  std::atomic<bool> shownTempo_{false};
  std::atomic<int> shownBeat_{0};
  std::atomic<int> shownHits_{0};
  std::atomic<uint8_t> shownPunch_{0};
  std::atomic<uint32_t> edits_{0};
};

}  // namespace clack
