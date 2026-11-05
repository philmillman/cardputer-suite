#pragma once
#include <cstdint>

namespace seq {

constexpr int kTracks = 8;
constexpr int kMaxSteps = 64;
constexpr int kPatterns = 16;
constexpr int kChordNotes = 6;
constexpr int kStepPoolSize = 2048;
constexpr int kCcLanes = 2;
constexpr int kChainLength = 32;
constexpr int kPpqn = 96;
constexpr int kTicksPerMidiClock = kPpqn / 24;
constexpr uint8_t kDefaultStepTicks = kPpqn / 4;  // a 16th note

struct Step {
  uint8_t count = 0;
  uint8_t notes[kChordNotes] = {};
  uint8_t velocity = 100;
  uint8_t gate = 75;           // percent of the step, over 100 ties into the next
  uint8_t probability = 100;   // percent
  uint8_t ratchet = 1;         // repeats within the step
};

// Most of a project's steps are empty, so only the used ones are stored. Keys
// stay sorted, which makes playback lookup a binary search with no index.
class StepPool {
 public:
  Step* find(uint8_t pattern, uint8_t track, uint8_t step);
  const Step* find(uint8_t pattern, uint8_t track, uint8_t step) const;
  // Returns nullptr when the pool is full.
  Step* findOrCreate(uint8_t pattern, uint8_t track, uint8_t step);
  void erase(uint8_t pattern, uint8_t track, uint8_t step);
  void clearPattern(uint8_t pattern);
  void clear() { size_ = 0; }
  int size() const { return size_; }

 private:
  static uint16_t makeKey(uint8_t pattern, uint8_t track, uint8_t step) {
    return static_cast<uint16_t>((pattern << 9) | (track << 6) | step);
  }
  int lowerBound(uint16_t key) const;
  void removeAt(int index);

  uint16_t keys_[kStepPoolSize];
  Step steps_[kStepPoolSize];
  int size_ = 0;
};

enum class ArpMode : uint8_t { Off, Up, Down, UpDown, Random, AsPlayed };

struct ArpConfig {
  ArpMode mode = ArpMode::Off;
  uint8_t rateTicks = 24;
  uint8_t octaves = 1;  // 1-4
  uint8_t gate = 50;    // percent of rateTicks
};

enum class Scale : uint8_t {
  Chromatic,
  Major,
  Minor,
  Dorian,
  Phrygian,
  Lydian,
  Mixolydian,
  HarmonicMinor,
  MajorPentatonic,
  MinorPentatonic,
  kCount,
};

enum class ChordGen : uint8_t {
  Off,
  Octave,
  Fifth,
  Power,
  Major,
  Minor,
  Sus2,
  Sus4,
  Major7,
  Minor7,
  kCount,
};

enum class VelocityCurve : uint8_t { Thru, Fixed, Scale, Compress };

struct FxConfig {
  int8_t transpose = 0;
  ChordGen chord = ChordGen::Off;
  Scale scale = Scale::Chromatic;
  uint8_t scaleRoot = 0;  // pitch class, 0 = C
  uint8_t echoRepeats = 0;
  uint8_t echoTicks = 24;
  uint8_t echoDecay = 70;       // percent of the previous repeat's velocity
  uint8_t humanizeTicks = 0;    // notes are late by up to this many ticks
  uint8_t humanizeVelocity = 0; // velocity varies by up to +/- this much
  VelocityCurve curve = VelocityCurve::Thru;
  uint8_t curveAmount = 100;
};

enum class CcShape : uint8_t { Off, Sine, Triangle, Ramp, Saw, Square, SampleHold, SmoothRandom };

struct CcLane {
  CcShape shape = CcShape::Off;
  uint8_t cc = 1;
  uint8_t low = 0;
  uint8_t high = 127;
  uint16_t periodTicks = kPpqn * 4;
};

struct Track {
  uint8_t channel = 0;
  uint8_t profile = 0;
  bool muted = false;
  uint8_t stepTicks = kDefaultStepTicks;
  ArpConfig arp;
  FxConfig fx;
  CcLane lanes[kCcLanes];
};

struct ChainEntry {
  uint8_t pattern = 0;
  uint8_t repeats = 1;
};

struct Project {
  Project();

  StepPool steps;
  Track tracks[kTracks];
  uint8_t lengths[kPatterns][kTracks];     // steps per track, 1..kMaxSteps
  uint16_t patternTicks[kPatterns];        // when a chain or queued change may switch
  ChainEntry chain[kChainLength];
  uint8_t chainLength = 0;
  uint32_t bpmHundredths = 12000;

  // Adds a note to a step's chord, or removes it if already there.
  // Returns false if the chord or the pool is full.
  bool toggleNote(uint8_t pattern, uint8_t track, uint8_t step, uint8_t note);
};

}  // namespace seq
