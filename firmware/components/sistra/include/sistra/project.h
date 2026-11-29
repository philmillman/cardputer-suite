#pragma once
#include <cstdint>

#include "sistra/audio.h"
#include "sistra/voice.h"

namespace sistra {

constexpr int kPatterns = 16;
constexpr int kMaxSteps = 64;
constexpr int kDefaultLength = 16;
constexpr int kProjectSamples = 32;  // sample slots a project can use
constexpr int kStepPoolSize = 2048;
constexpr int kLockPoolSize = 1024;
constexpr int kChainLength = 32;
constexpr int kPpqn = 96;
constexpr uint8_t kDefaultStepTicks = 24;  // a sixteenth
constexpr uint8_t kNoSample = 0xFF;
constexpr uint8_t kGateUnit = 8;  // a step's gate, in eighths of a step

// One trigger. A step that isn't stored is a rest.
struct Step {
  uint8_t velocity = 100;    // 1..127
  uint8_t gate = kGateUnit;  // in eighths of a step: 8 is one step, up to about 32 steps
  uint8_t probability = 100; // percent
  uint8_t ratchet = 1;       // 1..4 hits in the step
  int8_t nudge = 0;          // ticks early (negative) or late, up to half a step
};

// Only the used steps are kept, in order, so finding one is a binary search.
class StepPool {
 public:
  Step* find(int pattern, int track, int step);
  const Step* find(int pattern, int track, int step) const;
  Step* findOrCreate(int pattern, int track, int step);  // nullptr when full
  void erase(int pattern, int track, int step);
  void clearTrack(int pattern, int track);
  void clearPattern(int pattern);
  void copyPattern(int from, int to);
  void clear() { size_ = 0; }
  int size() const { return size_; }
  const Step& at(int i, int& pattern, int& track, int& step) const;
  static uint16_t key(int pattern, int track, int step) {
    return static_cast<uint16_t>((pattern << 10) | (track << 6) | step);
  }

 private:
  int lowerBound(uint16_t key) const;
  bool insertAt(int index, uint16_t key, const Step& step);
  void removeAt(int index);

  uint16_t keys_[kStepPoolSize];
  Step steps_[kStepPoolSize];
  int size_ = 0;
};

// What a step can change for itself, Elektron-style.
enum class Param : uint8_t {
  Pitch,       // value - 64 semitones
  Start,       // 0..255 of the sample
  Cutoff,      // 0..127
  Resonance,   // 0..127
  Level,       // 0..127
  DelaySend,   // 0..127
  ReverbSend,  // 0..127
  Sample,      // slot 0..31
  Reverse,     // 0 or 1
  LfoDepth,    // value - 100 percent
  FenvAmount,  // value - 100 percent
  kCount,
};
const char* paramName(Param p);
// The value a lock starts at, from the track's own setting.
struct Track;
uint8_t lockDefault(const Track& track, Param p);
uint8_t lockMax(Param p);

// Parameter locks, kept in order of step and parameter.
class LockPool {
 public:
  // -1 when the step has no lock for `p`.
  int get(int pattern, int track, int step, Param p) const;
  bool set(int pattern, int track, int step, Param p, uint8_t value);  // false when full
  void erase(int pattern, int track, int step, Param p);
  void eraseStep(int pattern, int track, int step);
  void clearTrack(int pattern, int track);
  void clearPattern(int pattern);
  void copyPattern(int from, int to);
  bool any(int pattern, int track, int step) const;
  void clear() { size_ = 0; }
  int size() const { return size_; }
  // All the locks on one step: `out[p]` is the value or -1.
  void forStep(int pattern, int track, int step, int16_t* out) const;

  struct Entry {
    uint16_t key;  // StepPool::key
    uint8_t param;
    uint8_t value;
  };
  const Entry& at(int i) const { return entries_[i]; }

 private:
  static uint32_t order(uint16_t key, uint8_t param) {
    return (static_cast<uint32_t>(key) << 8) | param;
  }
  int lowerBound(uint32_t order) const;

  Entry entries_[kLockPoolSize];
  int size_ = 0;
};

// How a track sounds. Every value is a byte or two, so it saves as it is.
struct Sound {
  uint8_t sample = kNoSample;  // slot in Project::samples
  int8_t pitch = 0;            // semitones, -24..24
  int8_t fine = 0;             // cents, -50..50
  uint16_t start = 0;          // 0..65535 of the sample
  uint16_t end = 65535;
  uint16_t loop = 0;           // loop start, 0..65535 of the way from start to end
  LoopMode loopMode = LoopMode::Off;
  bool reverse = false;
  bool oneShot = true;  // play to the end, whatever the gate
  uint8_t attack = 0;   // 0..127, see envelopeMs()
  uint8_t decay = 0;    // 0 holds
  uint8_t sustain = 127;
  uint8_t release = 20;
  FilterType filter = FilterType::Off;
  uint8_t cutoff = 127;
  uint8_t resonance = 0;
  uint8_t level = 100;  // 0..127
  uint8_t delaySend = 0;
  uint8_t reverbSend = 0;
  uint8_t choke = 0;  // 0, or a group 1..4
  uint8_t poly = 1;   // 1..4 notes at once

  // Modulation (sistra/mod.h). Depths are percent, -100..100.
  LfoShape lfoShape = LfoShape::Sine;
  uint8_t lfoRate = 4;  // index, see lfoRateName(): 1 bar
  ModTarget lfoTarget = ModTarget::Off;
  LfoTrigger lfoTrigger = LfoTrigger::Free;
  int8_t lfoDepth = 0;
  int8_t fenvAmount = 0;  // the filter envelope: 100 starts 4 octaves up
  uint8_t fenvDecay = 60;  // 0..127, see envelopeMs()
  int8_t velCutoff = 0;   // 100 moves the cutoff 4 octaves up at full velocity
  ModTarget tiltXTarget = ModTarget::Off;
  ModTarget tiltYTarget = ModTarget::Off;
  int8_t tiltXDepth = 0;
  int8_t tiltYDepth = 0;
};

struct Track {
  Sound sound;
  uint8_t stepTicks = kDefaultStepTicks;
  bool muted = false;
  bool solo = false;
  uint8_t note = 0;  // MIDI note that plays it; 0 means 36 + track
};

struct SampleSlot {
  char path[kPathLength] = "";  // under kSamplesFolder; empty when unused
  uint16_t rate = kSampleRate;
  bool used() const { return path[0] != '\0'; }
};

struct ChainEntry {
  uint8_t pattern = 0;
  uint8_t repeats = 1;
};

// Delay times that follow the tempo, in ticks.
constexpr int kDelaySyncs = 8;
const char* delaySyncName(int index);
uint16_t delaySyncTicks(int index);

struct Mix {
  uint8_t delaySync = 3;  // index into the delay times
  uint8_t delayFeedback = 50;
  uint8_t delayTone = 64;
  uint8_t delayReturn = 90;
  uint8_t reverbSize = 80;
  uint8_t reverbDecay = 90;
  uint8_t reverbDamp = 50;
  uint8_t reverbReturn = 90;
  uint8_t master = 100;
  // A shake of the board plays this track (0 is none, 1..16 a track), this many times at
  // 1/16 apart: a stutter.
  uint8_t shakeTrack = 0;
  uint8_t shakeRepeats = 4;
  // Saturation and grit on the whole mix, 0..127.
  uint8_t drive = 0;
  uint8_t grit = 0;
};

struct Project {
  char name[24] = "";  // what it was last saved as
  Track tracks[kTracks];
  SampleSlot samples[kProjectSamples];
  uint8_t lengths[kPatterns][kTracks];
  uint32_t bpmHundredths = 12000;
  uint8_t swing = 50;  // percent: 50 is straight, 75 a full triplet shuffle
  bool externalClock = false;
  uint8_t midiChannel = 9;  // 0..15; 9 is channel 10, the drums
  Mix mix;
  ChainEntry chain[kChainLength];
  uint8_t chainLength = 0;
  StepPool steps;
  LockPool locks;

  Project() { reset(); }
  // An empty project: no samples, no steps, 120 BPM.
  void reset();
  // The slot holding `path` at `rate`, adding it if there's room. -1 when full.
  int slotFor(const char* path, uint16_t rate);
  // Frees slots nothing uses any more, by track or lock.
  void dropUnusedSlots();
  uint8_t trackNote(int track) const {
    return tracks[track].note ? tracks[track].note : static_cast<uint8_t>(36 + track);
  }
  int length(int pattern, int track) const { return lengths[pattern][track]; }
  // Ticks until the pattern starts again: its longest track.
  uint32_t patternTicks(int pattern) const;
};

// 0..127 to milliseconds, about 1ms to 10s along a curve; 0 is 0.
float envelopeMs(uint8_t value);
// 0..127 to Hz, 20Hz to 16kHz.
float cutoffHz(uint8_t value);
// The most a shake can repeat its track.
constexpr int kMaxShakeRepeats = 8;
// A sound's modulation for one hit, with its locked depths (percent, -100..100), at `bpm`.
VoiceMod modFor(const Sound& sound, int lfoDepth, int fenvAmount, float bpm);
// Everything one note needs: the track's sound, with the step's locks over it.
// `locks` is from LockPool::forStep, or null. `extraSemitones` is for notes played from
// MIDI on a poly track.
VoiceParams voiceFor(const Project& project, int track, const int16_t* locks,
                     const SampleRef* samples, uint8_t velocity, int extraSemitones = 0);

}  // namespace sistra
