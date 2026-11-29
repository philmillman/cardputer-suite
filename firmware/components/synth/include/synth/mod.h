#pragma once
#include <cstdint>

#include "synth/dsp_tables.h"

// Modulation: two LFOs and four routes, one set per preset, shared by all six strings (and
// one per Sequencer part). Every route takes a source, scales it by its amount and adds it
// to a target. All of it runs once a block, every 2ms, where the voices already work out
// their pitch and filter.
namespace synth {

enum class LfoShape : uint8_t { Sine, Triangle, Ramp, Square, SampleHold, Smooth, kCount };

// When an LFO starts its cycle again. Free and Shake LFOs are shared by every note of the
// preset (or part), so they move together; a Note LFO is each note's own.
enum class LfoTrigger : uint8_t { Free, Note, Shake, kCount };

enum class ModSource : uint8_t {
  Off,
  Lfo1,      // -1..1
  Lfo2,      // -1..1
  TiltX,     // -1..1, right edge down is +
  TiltY,     // -1..1, top edge down is +
  Shake,     // 0..1, dies away after a shake
  Velocity,  // 0..1
  Key,       // -1..1 from two octaves below middle C to two above
  ModWheel,  // 0..1, CC1
  Pressure,  // 0..1, channel pressure, per string with a TriplePlay
  kCount,
};

// What a full-scale source (1, at amount 1) does to each target.
enum class ModTarget : uint8_t {
  Pitch,         // ±12 semitones
  Cutoff,        // ±4 octaves (Pad and Mono)
  Resonance,     // ±1, kept within the filter's range
  Level,         // ×0..2
  FmIndex,       // ×1/4..4 (FM)
  Detune,        // ±50 cents (Pad)
  SubLevel,      // ±1 (Mono)
  VibratoDepth,  // ±100 cents
  Lfo1Rate,      // ×1/8..8
  DelayMix,      // ±1, from the shared sources only: free LFOs, tilt, shake, mod wheel
  ReverbMix,     // ±1, likewise
  Drive,         // ±1, likewise
  kCount,
};

constexpr int kModLfos = 2;
constexpr int kModRoutes = 4;

struct ModLfo {
  LfoShape shape = LfoShape::Sine;
  LfoTrigger trigger = LfoTrigger::Free;
  float rateHz = 1.0f;
};

struct ModRoute {
  ModSource source = ModSource::Off;
  ModTarget target = ModTarget::Cutoff;
  float amount = 0.0f;  // -1..1
};

struct ModSettings {
  ModLfo lfo[kModLfos] = {{LfoShape::Sine, LfoTrigger::Free, 1.0f},
                          {LfoShape::Triangle, LfoTrigger::Free, 0.2f}};
  ModRoute route[kModRoutes];

  // True when any route does something.
  bool active() const {
    for (const ModRoute& r : route) {
      if (r.source != ModSource::Off && r.amount != 0.0f) return true;
    }
    return false;
  }
  bool targets(ModTarget t) const {
    for (const ModRoute& r : route) {
      if (r.source != ModSource::Off && r.amount != 0.0f && r.target == t) return true;
    }
    return false;
  }
};

// Everything a note reads that isn't its own, filled in once a block by Synth.
struct ModInputs {
  float tiltX = 0.0f;
  float tiltY = 0.0f;
  float shake = 0.0f;
  float wheel = 0.0f;
  float pressure[16] = {};
};

// One LFO's running state.
struct LfoState {
  float phase = 0.0f;  // 0..1
  float from = 0.0f;   // sample and hold, and smooth random: the last value and the next
  float to = 0.0f;

  void restart(uint32_t& rng) {
    phase = 0.0f;
    from = to;
    to = randomBipolar(rng);
  }

  // -1..1 at the current phase.
  float value(LfoShape shape) const {
    switch (shape) {
      case LfoShape::Sine:
        return sineLookup(phase);
      case LfoShape::Triangle:
        return phase < 0.5f ? 4.0f * phase - 1.0f : 3.0f - 4.0f * phase;
      case LfoShape::Ramp:
        return 2.0f * phase - 1.0f;
      case LfoShape::Square:
        return phase < 0.5f ? 1.0f : -1.0f;
      case LfoShape::SampleHold:
        return to;
      case LfoShape::Smooth: {
        const float s = phase * phase * (3.0f - 2.0f * phase);
        return from + (to - from) * s;
      }
      default:
        return 0.0f;
    }
  }

  // Moves on `cycles` of a cycle, picking the next random value at each wrap.
  void advance(float cycles, uint32_t& rng) {
    phase += cycles;
    if (phase >= 1.0f) {
      phase -= static_cast<float>(static_cast<int>(phase));
      from = to;
      to = randomBipolar(rng);
    }
  }

  static float randomBipolar(uint32_t& rng) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return static_cast<float>(rng >> 8) * (2.0f / 16777216.0f) - 1.0f;
  }
};

// Each target's offset for one block: what the routes add up to, before scaling.
struct ModSums {
  float t[static_cast<int>(ModTarget::kCount)] = {};
  float& operator[](ModTarget target) { return t[static_cast<int>(target)]; }
  float operator[](ModTarget target) const { return t[static_cast<int>(target)]; }
};

// What the sources are for one note (or, with `perNote` false, for the shared targets).
struct ModSourceValues {
  float v[static_cast<int>(ModSource::kCount)] = {};
};

inline void sumRoutes(const ModSettings& mod, const ModSourceValues& sources, ModSums& out) {
  for (const ModRoute& r : mod.route) {
    if (r.source == ModSource::Off || r.amount == 0.0f) continue;
    out[r.target] += sources.v[static_cast<int>(r.source)] * r.amount;
  }
}

// The scale for each target, as the comments on ModTarget give it.
constexpr float kModPitchSemis = 12.0f;
constexpr float kModCutoffOctaves = 4.0f;
constexpr float kModFmOctaves = 2.0f;
constexpr float kModDetuneCents = 50.0f;
constexpr float kModVibratoCents = 100.0f;
constexpr float kModRateOctaves = 3.0f;

}  // namespace synth
