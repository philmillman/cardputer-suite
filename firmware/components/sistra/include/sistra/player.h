#pragma once
#include <atomic>
#include <cstdint>

#include "midi/event.h"
#include "sistra/engine.h"
#include "sistra/project.h"

namespace sistra {

// What the UI asks of the audio task, through a queue.
struct PlayerCommand {
  enum Type : uint8_t {
    Play,          // from the top of the pattern, or the chain
    Stop,
    QueuePattern,  // `value`: switches at the end of this one, or at once when stopped
    PadOn,         // `track`, `velocity`
    PadOff,        // `track`
    Preview,       // `sample`, on its own channel
    StopPreview,
    Panic,
  };
  Type type = Play;
  uint8_t track = 0;
  uint8_t value = 0;
  uint8_t velocity = 100;
  SampleRef sample;
};

// The step sequencer, run by the audio task once per block before the engine renders, so
// every hit is placed on the frame it belongs to. It reads the project, so the audio task
// calls it with the project locked; when the UI has it, skip() keeps time instead.
class Player {
 public:
  static constexpr int kQueue = 48;

  Player(Project& project, Engine& engine) : project_(project), engine_(engine) {}

  // A project slot's sound in the pool. Set with the project locked; voices keep reading
  // the pool until it's written, which only happens with every voice stopped.
  void setSample(int slot, const SampleRef& ref);
  void clearSamples();
  const SampleRef& sample(int slot) const { return samples_[slot]; }

  void command(const PlayerCommand& c);
  // MIDI from USB: clock, start and stop when following, and notes that play tracks.
  void midi(const midi::Event& e);
  // The next block's sequencing, with the project locked.
  void process();
  // The next block without the project: hits already placed still land, new ones wait.
  void skip();
  // The next block with the audio paused, while the pool is written: everything moves
  // later by a block, so the music picks up where it was.
  void hold();
  // The board's motion, before each block: tilt -1..1, and a count that goes up with every
  // shake. A shake restarts Shake LFOs and plays the Mix's shake track.
  void setMotion(float tiltX, float tiltY, uint32_t shakes);

  // For the screens, read from the UI task without a lock.
  bool playing() const { return playing_.load(std::memory_order_relaxed); }
  int pattern() const { return pattern_.load(std::memory_order_relaxed); }
  int queuedPattern() const { return queued_.load(std::memory_order_relaxed); }
  int chainIndex() const { return chainIndex_.load(std::memory_order_relaxed); }
  int trackStep(int track) const { return trackStep_[track].load(std::memory_order_relaxed); }
  // Ticks since the track last looped, for recording onto the nearest step.
  uint32_t trackTick(int track) const {
    return trackTick_[track].load(std::memory_order_relaxed);
  }
  // Counts up every time the track plays, so a screen can flash it.
  uint32_t hits(int track) const { return hits_[track].load(std::memory_order_relaxed); }
  uint64_t frame() const { return frame_; }
  // The tempo the player is following: the project's, or the measured MIDI clock's.
  uint32_t bpmHundredths() const { return bpm_.load(std::memory_order_relaxed); }

 private:
  struct Event {
    uint64_t at = 0;  // frame
    uint8_t track = 0;
    bool on = true;
    // Pairs a note-off with its note-on, so a long gate can't release the next hit.
    uint8_t note = 0;
    uint8_t choke = 0;
    uint8_t poly = 1;
    VoiceParams params;
  };

  void start();
  void stop();
  void tick(int offset);
  void fire(int track, int stepIndex, const Step& step, float delayFrames, int offset);
  bool schedule(const Event& e);
  void dispatch();
  void applyMix();
  void endOfPattern();
  float framesPerTick() const;
  void pad(int track, uint8_t velocity, int extraSemitones, uint8_t note);
  // The Mix's shake track, its repeats 1/16 apart from the next frame.
  void stutter();
  uint32_t nextRandom();

  Project& project_;
  Engine& engine_;
  SampleRef samples_[kProjectSamples];

  uint64_t frame_ = 0;       // frames since start-up, at the start of the next block
  uint64_t tickAt_ = 0;      // when the next tick is due, in 1/65536 frames
  uint32_t patternTick_ = 0;
  uint32_t localTick_[kTracks] = {};
  Event queue_[kQueue];
  int queued_count_ = 0;
  int chainRepeat_ = 0;
  uint32_t random_ = 0x9E3779B9u;
  uint8_t nextNote_ = 0;
  uint32_t shakesSeen_ = 0;
  bool shakesKnown_ = false;
  bool shakePending_ = false;

  // Following MIDI clock: each clock is four ticks; the three after it are spread over
  // the time the last clock took.
  uint64_t lastClockFrame_ = 0;
  bool clocked_ = false;
  float clockFrames_ = 0.0f;  // frames between clocks, smoothed
  int extTicksLeft_ = 0;
  float extTickAt_ = 0.0f;    // frames from frame_ to the next spread tick

  std::atomic<bool> playing_{false};
  std::atomic<int> pattern_{0};
  std::atomic<int> queued_{-1};
  std::atomic<int> chainIndex_{-1};
  std::atomic<int> trackStep_[kTracks] = {};
  std::atomic<uint32_t> trackTick_[kTracks] = {};
  std::atomic<uint32_t> hits_[kTracks] = {};
  std::atomic<uint32_t> bpm_{12000};
};

}  // namespace sistra
