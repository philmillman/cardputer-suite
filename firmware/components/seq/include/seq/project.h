#pragma once
#include <cstdint>

#include "synth/patch.h"

namespace seq {

constexpr int kTracks = 8;
constexpr int kMaxSteps = 64;
constexpr int kPatterns = 16;
constexpr int kChordNotes = 6;
constexpr int kStepPoolSize = 2048;
constexpr int kCcMods = 4;
constexpr int kChainLength = 32;
constexpr int kPpqn = 96;
constexpr int kTicksPerMidiClock = kPpqn / 24;
constexpr uint8_t kDefaultStepTicks = kPpqn / 4;  // a 16th note
constexpr uint8_t kMaxSynthVoices = 6;  // the internal synth's voices, shared by its tracks
constexpr int kSoundNameLength = 16;     // a user preset's name, as copied into a project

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
  int countPattern(uint8_t pattern) const;
  void clear() { size_ = 0; }
  int size() const { return size_; }
  // The i-th used step, in pattern, track, step order.
  const Step& at(int i, uint8_t& pattern, uint8_t& track, uint8_t& step) const {
    pattern = static_cast<uint8_t>(keys_[i] >> 9);
    track = static_cast<uint8_t>((keys_[i] >> 6) & 7);
    step = static_cast<uint8_t>(keys_[i] & 63);
    return steps_[i];
  }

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

// Motion is the board's IMU: its tilt or how hard it's shaken.
enum class ModSource : uint8_t { Off, Lfo, Envelope, Motion };

enum class LfoShape : uint8_t { Sine, Triangle, Ramp, Saw, Square, SampleHold, SmoothRandom };

struct LfoConfig {
  LfoShape shape = LfoShape::Triangle;
  uint16_t periodTicks = kPpqn * 4;
  uint8_t phase = 0;       // percent of a cycle
  bool retrigger = false;  // restart on each note, instead of staying locked to the transport
};

enum class EnvTrigger : uint8_t {
  Note,     // every note the track plays, with a chord counting once
  Legato,   // only a note that starts while the track is silent
  Pattern,  // each pass of the pattern, with no notes needed
  Shake,    // each shake of the board, with no notes needed
};

// Times are in ticks, so they follow the tempo.
struct EnvConfig {
  EnvTrigger trigger = EnvTrigger::Note;
  bool oneShot = false;  // run through the decay and release however short the notes are
  uint16_t attackTicks = 0;
  uint16_t decayTicks = kPpqn / 2;
  uint8_t sustain = 0;  // percent of the way from low to high
  uint16_t releaseTicks = kPpqn / 4;
};

enum class MotionAxis : uint8_t { TiltX, TiltY, Shake };

// The board's motion, from low (tilted fully left or towards you, or still) to high (fully
// right or away from you, or shaken hard), level in the middle.
struct MotionConfig {
  MotionAxis axis = MotionAxis::TiltX;
};

constexpr int kMaxDepth = 127;

// Drives one CC from an LFO, an envelope or the board's motion. Unipolar, it moves from
// low to high; set low above high to invert it. Bipolar, low is a centre it swings either
// side of by depth, clipped to 0..127; a negative depth inverts it.
struct CcMod {
  ModSource source = ModSource::Off;
  uint8_t cc = 1;
  uint8_t low = 0;
  uint8_t high = 127;
  int8_t channel = -1;  // -1 follows the track; set it to reach gear the track doesn't play
  bool bipolar = false;
  int8_t depth = 0;     // bipolar only, -kMaxDepth..kMaxDepth
  bool solo = false;    // LFO mode: while any modulator is soloed, only soloed ones send
  LfoConfig lfo;
  EnvConfig env;
  MotionConfig motion;

  // The CC value for a level from 0 to 1.
  int valueAt(float level) const;
  // Switches between unipolar and bipolar, keeping the same sweep as near as it can.
  void setBipolar(bool on);
};

struct Track {
  uint8_t channel = 0;
  uint8_t profile = 0;
  bool muted = false;
  bool solo = false;  // while any track is soloed, only soloed ones play
  uint8_t stepTicks = kDefaultStepTicks;
  ArpConfig arp;
  FxConfig fx;
  CcMod mods[kCcMods];
  // The internal synth's sound for this track, when its profile is the synth: a factory
  // preset, how many of the synth's voices it may use, and its level in percent.
  uint8_t synthPreset = 0;
  uint8_t synthVoices = kMaxSynthVoices;
  uint8_t synthLevel = 100;
  // Or a user preset's sound, copied in so the project keeps it wherever it goes. Then
  // synthPreset means nothing.
  bool synthCustom = false;
  char synthName[kSoundNameLength + 1] = "";
  synth::Patch synthPatch;
  synth::ModSettings synthMod;  // the user preset's modulation, with its sound
};

struct ChainEntry {
  uint8_t pattern = 0;
  uint8_t repeats = 1;
};

struct Project {
  Project();
  // Back to an empty project, in place. A Project is 27KB, so assigning a fresh one would
  // need that much stack for the temporary.
  void reset();

  StepPool steps;
  Track tracks[kTracks];
  uint8_t lengths[kPatterns][kTracks];     // steps per track, 1..kMaxSteps
  uint16_t patternTicks[kPatterns];        // when a chain or queued change may switch
  ChainEntry chain[kChainLength];
  uint8_t chainLength = 0;
  uint32_t bpmHundredths = 12000;
  // Percent: 50 is straight, 75 a full triplet shuffle. Every second step of each track
  // plays this much later.
  uint8_t swing = 50;
  // The factory preset whose effects the internal synth uses. Each track picks its own
  // sound; the effects are shared.
  uint8_t internalPreset = 0;
  // Or a user preset's effects, copied in as a track's sound is.
  bool fxCustom = false;
  char fxName[kSoundNameLength + 1] = "";
  synth::FxSettings fx;
  bool externalClock = false;

  // Adds a note to a step's chord, or removes it if already there.
  // Returns false if the chord or the pool is full.
  bool toggleNote(uint8_t pattern, uint8_t track, uint8_t step, uint8_t note);
  // Adds a note if the chord doesn't have it already. Returns false if it's full.
  bool addNote(uint8_t pattern, uint8_t track, uint8_t step, uint8_t note);
  // Replaces pattern `to` with a copy of `from`: its steps, its tracks' lengths and its
  // length in bars. False, changing nothing, when the step pool hasn't room.
  bool copyPattern(uint8_t from, uint8_t to);
  // A track that's muted, or that isn't soloed while another is.
  bool silenced(int track) const;
};

constexpr uint8_t kMinSwing = 50;
constexpr uint8_t kMaxSwing = 75;

}  // namespace seq
