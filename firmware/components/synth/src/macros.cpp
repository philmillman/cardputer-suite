#include "synth/macros.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace synth {
namespace {

constexpr float kMinDelaySeconds = 0.05f;
constexpr float kMaxDelaySeconds = 0.74f;  // inside Effects::kDelayCapacity
constexpr float kMaxGlideSeconds = 0.4f;
constexpr float kMaxFeedback = 0.95f;
constexpr float kMaxReverbDecay = 0.98f;

uint8_t percentOf(float value, float lo, float hi) {
  const float t = (value - lo) / (hi - lo);
  return static_cast<uint8_t>(std::lround(std::clamp(t, 0.0f, 1.0f) * 100.0f));
}

float fromPercent(uint8_t value, float lo, float hi) {
  return lo + (hi - lo) * static_cast<float>(value) / 100.0f;
}

// -1..1, with 0 at 50.
float offset(uint8_t value) { return (static_cast<float>(value) - 50.0f) / 50.0f; }

bool hasEngine(const Preset& preset, Engine engine) {
  const int count = preset.perString ? kVoices : 1;
  for (int i = 0; i < count; ++i) {
    if (preset.patches[i].engine == engine) return true;
  }
  return false;
}

void applyTone(const Macros& m, Patch& p) {
  const float bright = offset(m[Macro::Brightness]);
  const float reso = offset(m[Macro::Resonance]);
  const float attack = std::exp2(3.0f * offset(m[Macro::Attack]));
  const float release = std::exp2(2.0f * offset(m[Macro::Release]));
  const float character = offset(m[Macro::Character]);

  if (p.engine == Engine::Fm) {
    p.fmIndex *= std::exp2(1.5f * bright);
    p.fmIndexDecay *= std::exp2(1.5f * character);
  } else {
    p.cutoffHz *= std::exp2(2.0f * bright);
    p.resonance = std::clamp(p.resonance + 0.45f * reso, 0.0f, 0.95f);
  }
  if (p.engine == Engine::Pad) p.detuneCents *= std::exp2(1.5f * character);
  if (p.engine == Engine::Mono) p.subLevel = std::clamp(p.subLevel + 0.5f * character, 0.0f, 1.0f);

  p.amp.attack *= attack;
  p.filterEnv.attack *= attack;
  p.amp.release *= release;
  p.filterEnv.release *= release;
}

}  // namespace

bool Macros::operator==(const Macros& o) const {
  for (int i = 0; i < kMacroCount; ++i) {
    if (value[i] != o.value[i]) return false;
  }
  return true;
}

const char* macroName(Macro m) {
  switch (m) {
    case Macro::Brightness: return "Brightness";
    case Macro::Resonance: return "Resonance";
    case Macro::Attack: return "Attack";
    case Macro::Release: return "Release";
    case Macro::Character: return "Character";
    case Macro::Glide: return "Glide";
    case Macro::Ensemble: return "Ensemble";
    case Macro::DelayMix: return "Delay mix";
    case Macro::DelayTime: return "Delay time";
    case Macro::DelayFeedback: return "Delay repeats";
    case Macro::ReverbMix: return "Reverb mix";
    case Macro::ReverbDecay: return "Reverb decay";
    default: return "?";
  }
}

bool macroIsRelative(Macro m) { return m <= Macro::Character; }

bool macroApplies(Macro m, const Preset& preset) {
  switch (m) {
    case Macro::Resonance:
      return hasEngine(preset, Engine::Pad) || hasEngine(preset, Engine::Mono);
    case Macro::Glide: return hasEngine(preset, Engine::Mono);
    default: return true;
  }
}

Macros presetMacros(const Preset& preset) {
  Macros m;
  for (int i = 0; i <= static_cast<int>(Macro::Character); ++i) m.value[i] = 50;
  m[Macro::Glide] = percentOf(preset.patches[0].glideSeconds, 0.0f, kMaxGlideSeconds);
  m[Macro::Ensemble] = percentOf(preset.fx.ensembleMix, 0.0f, 1.0f);
  m[Macro::DelayMix] = percentOf(preset.fx.delayMix, 0.0f, 1.0f);
  m[Macro::DelayTime] = percentOf(preset.fx.delaySeconds, kMinDelaySeconds, kMaxDelaySeconds);
  m[Macro::DelayFeedback] = percentOf(preset.fx.delayFeedback, 0.0f, kMaxFeedback);
  m[Macro::ReverbMix] = percentOf(preset.fx.reverbMix, 0.0f, 1.0f);
  m[Macro::ReverbDecay] = percentOf(preset.fx.reverbDecay, 0.0f, kMaxReverbDecay);
  return m;
}

void applyMacros(const Preset& base, const Macros& m, Preset& out) {
  out = base;
  const Macros neutral = presetMacros(base);
  bool tone = false;
  for (int i = 0; i <= static_cast<int>(Macro::Character); ++i) tone |= m.value[i] != 50;
  const bool glide = m[Macro::Glide] != neutral[Macro::Glide];
  for (Patch& p : out.patches) {
    if (tone) applyTone(m, p);
    if (glide && p.engine == Engine::Mono) {
      p.glideSeconds = fromPercent(m[Macro::Glide], 0.0f, kMaxGlideSeconds);
    }
  }

  // Only the effects that moved, so the rest keep their exact preset values.
  auto changed = [&](Macro macro) { return m[macro] != neutral[macro]; };
  FxSettings& fx = out.fx;
  if (changed(Macro::Ensemble)) fx.ensembleMix = fromPercent(m[Macro::Ensemble], 0.0f, 1.0f);
  if (changed(Macro::DelayMix)) fx.delayMix = fromPercent(m[Macro::DelayMix], 0.0f, 1.0f);
  if (changed(Macro::DelayTime)) {
    fx.delaySeconds = fromPercent(m[Macro::DelayTime], kMinDelaySeconds, kMaxDelaySeconds);
  }
  if (changed(Macro::DelayFeedback)) {
    fx.delayFeedback = fromPercent(m[Macro::DelayFeedback], 0.0f, kMaxFeedback);
  }
  if (changed(Macro::ReverbMix)) fx.reverbMix = fromPercent(m[Macro::ReverbMix], 0.0f, 1.0f);
  if (changed(Macro::ReverbDecay)) {
    fx.reverbDecay = fromPercent(m[Macro::ReverbDecay], 0.0f, kMaxReverbDecay);
  }
}

void formatMacro(Macro m, uint8_t value, char* out, int size) {
  const auto n = static_cast<size_t>(size);
  if (macroIsRelative(m)) {
    const int d = static_cast<int>(value) - 50;
    std::snprintf(out, n, d == 0 ? "0" : "%+d", d);
    return;
  }
  switch (m) {
    case Macro::Glide:
      std::snprintf(out, n, "%d ms",
                    static_cast<int>(std::lround(fromPercent(value, 0.0f, kMaxGlideSeconds) * 1000.0f)));
      return;
    case Macro::DelayTime:
      std::snprintf(out, n, "%d ms",
                    static_cast<int>(std::lround(
                        fromPercent(value, kMinDelaySeconds, kMaxDelaySeconds) * 1000.0f)));
      return;
    default:
      std::snprintf(out, n, "%d%%", value);
      return;
  }
}

}  // namespace synth
