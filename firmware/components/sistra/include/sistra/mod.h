#pragma once
#include <cmath>
#include <cstdint>

// A sound's modulation: one LFO, a filter envelope that only decays, and the board's tilt,
// each moving one of a few targets. Worked out once a block (2ms), between the frame loops,
// so a voice with none of it plays exactly as it always has.
namespace sistra {

enum class LfoShape : uint8_t { Sine, Triangle, Ramp, Square, SampleHold, Smooth, kCount };

// When the LFO starts its cycle again. Free and Shake LFOs are the track's, shared by its
// notes; a Hit LFO is each hit's own.
enum class LfoTrigger : uint8_t { Free, Hit, Shake, kCount };

// What a full-depth source does to each target.
enum class ModTarget : uint8_t {
  Off,
  Pitch,   // ±12 semitones
  Cutoff,  // ±4 octaves, with the filter on
  Level,   // ×0..2
  Start,   // ±half the sample, at the hit only
  kCount,
};

constexpr float kModPitchSemis = 12.0f;
constexpr float kModCutoffOctaves = 4.0f;
constexpr float kModStart = 0.5f;

// LFO rates: eight that follow the tempo, then eight in Hz.
constexpr int kLfoRates = 16;
constexpr int kSyncedLfoRates = 8;
const char* lfoRateName(int index);
// Cycles a second at `bpm`.
float lfoRateHz(int index, float bpm);

// What a hit needs to move as it plays, from its track's sound. Every hit waiting in the
// player's queue and every voice carries one, so it's kept to 14 bytes: depths in percent,
// and the voice turns them into floats a block at a time.
struct VoiceMod {
  LfoShape shape = LfoShape::Sine;
  LfoTrigger trigger = LfoTrigger::Free;
  ModTarget lfoTarget = ModTarget::Off;
  ModTarget tiltXTarget = ModTarget::Off;
  ModTarget tiltYTarget = ModTarget::Off;
  int8_t lfoDepth = 0;  // percent, -100..100
  int8_t tiltXDepth = 0;
  int8_t tiltYDepth = 0;
  int8_t fenvAmount = 0;  // percent of 4 octaves, where the filter envelope starts
  uint16_t lfoCentiHz = 100;  // the LFO's rate in hundredths of a Hz
  uint16_t fenvDecayMs = 200;

  static float depth(int8_t percent) { return static_cast<float>(percent) * 0.01f; }
  float lfoHz() const { return static_cast<float>(lfoCentiHz) * 0.01f; }
  float fenvOctaves() const { return depth(fenvAmount) * kModCutoffOctaves; }

  static bool moves(ModTarget target, int8_t depth) {
    return target != ModTarget::Off && target != ModTarget::Start && depth != 0;
  }
  // Anything that changes as the hit plays.
  bool active() const {
    return moves(lfoTarget, lfoDepth) || moves(tiltXTarget, tiltXDepth) ||
           moves(tiltYTarget, tiltYDepth) || fenvAmount != 0;
  }
  bool movesStart() const {
    return (lfoTarget == ModTarget::Start && lfoDepth != 0) ||
           (tiltXTarget == ModTarget::Start && tiltXDepth != 0) ||
           (tiltYTarget == ModTarget::Start && tiltYDepth != 0);
  }
};
static_assert(sizeof(VoiceMod) == 14, "VoiceMod is in every queued hit");

// One LFO's running state.
struct Lfo {
  float phase = 0.0f;  // 0..1
  float from = 0.0f;   // the random shapes' last value and the next
  float to = 0.0f;

  // -1..1 at the current phase.
  float value(LfoShape shape) const {
    switch (shape) {
      case LfoShape::Sine: return std::sin(6.2831853f * phase);
      case LfoShape::Triangle: return phase < 0.5f ? 4.0f * phase - 1.0f : 3.0f - 4.0f * phase;
      case LfoShape::Ramp: return 2.0f * phase - 1.0f;
      case LfoShape::Square: return phase < 0.5f ? 1.0f : -1.0f;
      case LfoShape::SampleHold: return to;
      case LfoShape::Smooth: return from + (to - from) * phase * phase * (3.0f - 2.0f * phase);
      default: return 0.0f;
    }
  }
  void advance(float cycles, uint32_t& rng) {
    phase += cycles;
    if (phase >= 1.0f) {
      phase -= static_cast<float>(static_cast<int>(phase));
      from = to;
      to = random(rng);
    }
  }
  void restart(uint32_t& rng) {
    phase = 0.0f;
    from = to;
    to = random(rng);
  }
  static float random(uint32_t& rng) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return static_cast<float>(rng >> 8) * (2.0f / 16777216.0f) - 1.0f;
  }
};

// The targets' offsets for one block.
struct ModOffsets {
  float semis = 0.0f;
  float octaves = 0.0f;
  float level = 0.0f;  // the gain is 1 + level, kept within 0..2
  float start = 0.0f;  // fraction of the sample

  void add(ModTarget target, float v) {
    switch (target) {
      case ModTarget::Pitch: semis += v * kModPitchSemis; break;
      case ModTarget::Cutoff: octaves += v * kModCutoffOctaves; break;
      case ModTarget::Level: level += v; break;
      case ModTarget::Start: start += v * kModStart; break;
      default: break;
    }
  }
};

}  // namespace sistra
