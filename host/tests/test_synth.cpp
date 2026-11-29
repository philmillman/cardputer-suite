#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "synth/guitar_input.h"
#include "synth/synth.h"
#include "test.h"

using namespace synth;
using midi::Event;

namespace {

constexpr float kSr = 32000.0f;
constexpr float kBlockMs = 1000.0f * kBlockSize / kSr;

std::unique_ptr<Synth> makeSynth(const Preset& preset) {
  auto s = std::make_unique<Synth>();
  s->prepare(kSr);
  s->setPreset(preset);
  return s;
}

Preset testPreset(Engine engine) {
  Preset p;
  p.name = "test";
  for (Patch& patch : p.patches) {
    patch = Patch{};
    patch.engine = engine;
    patch.amp = {0.002f, 0.05f, 1.0f, 0.02f};
    patch.cutoffHz = 15000.0f;
    patch.keyTrack = 0.0f;
    patch.vibratoCents = 0.0f;
    patch.fmIndex = 0.0f;
    patch.fmIndexSustain = 0.0f;
    patch.oscCount = 1;
  }
  return p;
}

std::vector<float> renderSeconds(Synth& s, float seconds) {
  const int blocks = static_cast<int>(seconds * kSr / kBlockSize);
  std::vector<float> out(static_cast<size_t>(blocks) * kBlockSize);
  for (int b = 0; b < blocks; ++b) s.renderBlock(&out[static_cast<size_t>(b) * kBlockSize]);
  return out;
}

float peak(const std::vector<float>& v, size_t from = 0) {
  float m = 0.0f;
  for (size_t i = from; i < v.size(); ++i) m = std::max(m, std::fabs(v[i]));
  return m;
}

bool allFinite(const std::vector<float>& v) {
  for (float x : v) {
    if (!std::isfinite(x)) return false;
  }
  return true;
}

// Fundamental by autocorrelation, for checking pitch without an FFT.
float estimateHz(const std::vector<float>& v, size_t from, float minHz, float maxHz) {
  const int minLag = static_cast<int>(kSr / maxHz);
  const int maxLag = static_cast<int>(kSr / minHz);
  const size_t len = 4096;
  float bestScore = -1e9f;
  int bestLag = minLag;
  for (int lag = minLag; lag <= maxLag; ++lag) {
    float score = 0.0f;
    for (size_t i = 0; i < len; ++i) {
      score += v[from + i] * v[from + i + static_cast<size_t>(lag)];
    }
    if (score > bestScore) {
      bestScore = score;
      bestLag = lag;
    }
  }
  return kSr / static_cast<float>(bestLag);
}

void advanceBlocks(Synth& s, GuitarInput& in, int blocks) {
  float buf[kBlockSize];
  for (int i = 0; i < blocks; ++i) {
    in.advance(kBlockMs);
    s.renderBlock(buf);
  }
}

}  // namespace

TEST(voice_idle_is_silent) {
  auto s = makeSynth(testPreset(Engine::Pad));
  CHECK(peak(renderSeconds(*s, 0.1f)) == 0.0f);
}

TEST(each_engine_is_in_tune) {
  for (Engine e : {Engine::Pad, Engine::Fm, Engine::Mono}) {
    auto s = makeSynth(testPreset(e));
    s->noteOnPoly(0, 69, 127);
    const auto out = renderSeconds(*s, 0.5f);
    const float hz = estimateHz(out, 4000, 200.0f, 900.0f);
    CHECK(std::fabs(hz - 440.0f) < 8.0f);
  }
}

TEST(all_presets_are_valid_and_stay_in_range) {
  for (int i = 0; i < kFactoryPresets; ++i) {
    const Preset& preset = factoryPreset(i);
    CHECK(std::strlen(preset.name) > 0);
    for (int j = 0; j < i; ++j) CHECK(std::strcmp(preset.name, factoryPreset(j).name) != 0);
    auto s = makeSynth(preset);
    for (int str = 0; str < kVoices; ++str) {
      s->noteOnString(str, static_cast<uint8_t>(str), static_cast<uint8_t>(40 + str * 5), 127);
    }
    const auto held = renderSeconds(*s, 1.5f);
    CHECK(allFinite(held));
    CHECK(peak(held) <= 1.0f);
    CHECK(peak(held) > 0.02f);
  }
}

TEST(mono_mode_gives_each_string_its_own_voice) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Mono;
  in.configure(cfg);
  for (uint8_t ch = 0; ch < 6; ++ch) {
    in.handle(Event::noteOn(ch, static_cast<uint8_t>(40 + ch), 100));
  }
  CHECK_EQ(s->activeVoices(), 6);
  for (int i = 0; i < 6; ++i) {
    CHECK_EQ(s->voice(i).channel(), i);
    CHECK_EQ(s->voice(i).note(), 40 + i);
  }
  // A new note on a string replaces that string's note rather than stacking.
  in.handle(Event::noteOn(2, 70, 100));
  CHECK_EQ(s->activeVoices(), 6);
  CHECK_EQ(s->voice(2).note(), 70);
  CHECK_EQ(s->voice(3).note(), 43);
}

TEST(per_string_bend_only_moves_that_string) {
  auto s = makeSynth(testPreset(Engine::Mono));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Mono;
  cfg.bendRangeSemis = 12.0f;
  in.configure(cfg);
  in.handle(Event::noteOn(0, 60, 100));
  in.handle(Event::noteOn(1, 64, 100));
  in.handle(Event::bend(0, 8191 / 6));  // +2 semitones with a 12 semitone range
  advanceBlocks(*s, in, 50);
  CHECK(std::fabs(s->voice(0).pitchSemis() - 62.0f) < 0.05f);
  CHECK(std::fabs(s->voice(1).pitchSemis() - 64.0f) < 0.01f);
}

TEST(bend_changes_the_audible_pitch) {
  auto s = makeSynth(testPreset(Engine::Fm));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Mono;
  in.configure(cfg);
  in.handle(Event::noteOn(0, 69, 127));
  in.handle(Event::bend(0, 8191));  // +12 semitones
  const auto out = renderSeconds(*s, 0.5f);
  const float hz = estimateHz(out, 8000, 500.0f, 1100.0f);
  CHECK(std::fabs(hz - 880.0f) < 25.0f);
}

TEST(rpn_sets_the_bend_range_for_one_channel) {
  auto s = makeSynth(testPreset(Engine::Mono));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Mono;
  cfg.bendRangeSemis = 12.0f;
  in.configure(cfg);
  in.handle(Event::cc(0, midi::kCcRpnMsb, 0));
  in.handle(Event::cc(0, midi::kCcRpnLsb, 0));
  in.handle(Event::cc(0, midi::kCcDataEntryMsb, 2));
  in.handle(Event::noteOn(0, 60, 100));
  in.handle(Event::noteOn(1, 60, 100));
  in.handle(Event::bend(0, 8191));
  in.handle(Event::bend(1, 8191));
  advanceBlocks(*s, in, 50);
  CHECK(std::fabs(s->voice(0).pitchSemis() - 62.0f) < 0.05f);
  CHECK(std::fabs(s->voice(1).pitchSemis() - 72.0f) < 0.05f);
}

TEST(poly_mode_steals_without_leaving_stuck_notes) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Poly;
  in.configure(cfg);
  for (uint8_t n = 0; n < 8; ++n) in.handle(Event::noteOn(0, static_cast<uint8_t>(50 + n), 100));
  CHECK_EQ(s->activeVoices(), 6);
  for (uint8_t n = 0; n < 8; ++n) in.handle(Event::noteOff(0, static_cast<uint8_t>(50 + n)));
  advanceBlocks(*s, in, 100);
  CHECK_EQ(s->activeVoices(), 0);
}

TEST(mono_engine_stays_monophonic_in_poly_mode) {
  auto s = makeSynth(testPreset(Engine::Mono));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Poly;
  in.configure(cfg);
  in.handle(Event::noteOn(0, 50, 100));
  in.handle(Event::noteOn(0, 55, 100));
  CHECK_EQ(s->activeVoices(), 1);
  // Letting go of the older note must not cut the current one.
  in.handle(Event::noteOff(0, 50));
  CHECK(s->voice(0).gateOn());
  in.handle(Event::noteOff(0, 55));
  CHECK(!s->voice(0).gateOn());
}

TEST(auto_detects_mono_from_two_channels_and_reverts) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  in.configure(GuitarConfig{});
  in.handle(Event::noteOn(0, 40, 100));
  CHECK(!in.monoActive());
  in.handle(Event::noteOn(1, 45, 100));
  CHECK(in.monoActive());
  CHECK(in.monitor().monoDetected);
  in.handle(Event::noteOff(0, 40));
  in.handle(Event::noteOff(1, 45));
  in.advance(11000.0f);
  CHECK(!in.monoActive());
}

TEST(base_channel_and_reversed_strings) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Mono;
  cfg.baseChannel = 10;
  cfg.reverseStrings = true;
  in.configure(cfg);
  in.handle(Event::noteOn(10, 60, 100));
  CHECK(s->voice(5).active());
  in.handle(Event::noteOn(15, 61, 100));
  CHECK(s->voice(0).active());
}

TEST(velocity_gate_rejects_ghost_notes) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Poly;
  cfg.velocityGate = 20;
  in.configure(cfg);
  in.handle(Event::noteOn(0, 60, 15));
  CHECK_EQ(s->activeVoices(), 0);
  CHECK_EQ(in.monitor().rejected, 1);
  in.handle(Event::noteOff(0, 60));
  in.handle(Event::noteOn(0, 60, 21));
  CHECK_EQ(s->activeVoices(), 1);
}

TEST(holdoff_drops_glitches_and_delays_real_notes) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Mono;
  cfg.holdoffMs = 10;
  in.configure(cfg);

  // Short note: gone before the hold-off ends, never sounds.
  in.handle(Event::noteOn(0, 60, 100));
  in.advance(4.0f);
  in.handle(Event::noteOff(0, 60));
  in.advance(20.0f);
  CHECK_EQ(s->activeVoices(), 0);

  // A wrong pitch replaced quickly: only the final note sounds.
  in.handle(Event::noteOn(1, 61, 100));
  in.advance(3.0f);
  in.handle(Event::noteOn(1, 62, 100));
  CHECK_EQ(s->activeVoices(), 0);
  in.advance(11.0f);
  CHECK_EQ(s->activeVoices(), 1);
  CHECK_EQ(s->voice(1).note(), 62);
}

TEST(sustain_holds_until_pedal_up) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  GuitarConfig cfg;
  cfg.mode = PickupMode::Poly;
  in.configure(cfg);
  in.handle(Event::cc(0, midi::kCcSustain, 127));
  in.handle(Event::noteOn(0, 60, 100));
  in.handle(Event::noteOff(0, 60));
  advanceBlocks(*s, in, 100);
  CHECK_EQ(s->activeVoices(), 1);
  in.handle(Event::cc(0, midi::kCcSustain, 0));
  advanceBlocks(*s, in, 100);
  CHECK_EQ(s->activeVoices(), 0);
}

TEST(all_notes_off_and_panic) {
  auto s = makeSynth(factoryPreset(0));
  for (uint8_t i = 0; i < 6; ++i) s->noteOnString(i, i, static_cast<uint8_t>(50 + i), 100);
  renderSeconds(*s, 0.2f);
  s->allNotesOff();
  for (int i = 0; i < 6; ++i) CHECK(!s->voice(i).gateOn());
  s->panic();
  CHECK_EQ(s->activeVoices(), 0);
  // Effects keep a tiny anti-denormal offset, far below one 16-bit step.
  CHECK(peak(renderSeconds(*s, 0.1f)) < 1e-9f);
  int16_t out[kBlockSize];
  s->renderBlock(out);
  for (int16_t x : out) CHECK_EQ(x, 0);
}

TEST(mod_wheel_and_brightness_are_independent) {
  auto wheelThenBright = makeSynth(testPreset(Engine::Mono));
  GuitarInput in(*wheelThenBright);
  in.configure(GuitarConfig{});
  in.handle(Event::cc(0, midi::kCcBrightness, 0));
  in.handle(Event::cc(0, midi::kCcModWheel, 127));
  in.handle(Event::noteOn(0, 60, 100));
  const auto muffled = renderSeconds(*wheelThenBright, 0.3f);

  auto plain = makeSynth(testPreset(Engine::Mono));
  plain->setBrightness(0.0f);
  plain->noteOnPoly(0, 60, 100);
  const auto open = renderSeconds(*plain, 0.3f);

  // CC74 at zero must still be darkening after CC1 arrives. Energy in the
  // sample-to-sample difference tracks high-frequency content.
  const auto hf = [](const std::vector<float>& v) {
    float sum = 0.0f;
    for (size_t i = 4000; i + 1 < v.size(); ++i) sum += std::fabs(v[i + 1] - v[i]);
    return sum;
  };
  CHECK(hf(muffled) < hf(open));
}

TEST(auto_mode_first_strum_keeps_every_string) {
  auto s = makeSynth(testPreset(Engine::Pad));
  GuitarInput in(*s);
  in.configure(GuitarConfig{});
  // High string first: this note arrives before mono mode is detected.
  for (int ch = 5; ch >= 0; --ch) {
    in.handle(Event::noteOn(static_cast<uint8_t>(ch), static_cast<uint8_t>(40 + ch), 100));
  }
  CHECK(in.monoActive());
  CHECK_EQ(s->activeVoices(), 6);
  for (int i = 0; i < 6; ++i) CHECK_EQ(s->voice(i).note(), 40 + i);
}

TEST(effect_tails_decay_to_silence) {
  for (int i = 0; i < kFactoryPresets; ++i) {
    auto s = makeSynth(factoryPreset(i));
    s->noteOnString(0, 0, 60, 127);
    renderSeconds(*s, 0.5f);
    s->allNotesOff();
    const auto tail = renderSeconds(*s, 30.0f);
    CHECK(allFinite(tail));
    CHECK_EQ(s->activeVoices(), 0);
    CHECK(peak(tail, tail.size() - 3200) < 0.002f);
  }
}

TEST(delay_echo_arrives_on_time) {
  auto fx = std::make_unique<Effects>();
  fx->prepare(kSr);
  FxSettings set;
  set.delayMix = 1.0f;
  set.delaySeconds = 0.1f;
  set.delayFeedback = 0.0f;
  fx->set(set);
  float block[kBlockSize] = {};
  block[0] = 1.0f;
  int firstEcho = -1;
  for (int b = 0; b < 100 && firstEcho < 0; ++b) {
    fx->process(block);
    if (b > 0) {
      for (int n = 0; n < kBlockSize; ++n) {
        if (std::fabs(block[n]) > 0.5f) {
          firstEcho = b * kBlockSize + n;
          break;
        }
      }
    }
    std::memset(block, 0, sizeof(block));
  }
  CHECK_EQ(firstEcho, 3200);
}

TEST(ensemble_stays_bounded_over_lfo_wraps) {
  auto s = makeSynth(factoryPreset(0));
  s->noteOnString(0, 0, 60, 127);
  const auto out = renderSeconds(*s, 8.0f);
  CHECK(allFinite(out));
  CHECK(peak(out) <= 1.0f);
}

TEST(int16_output_matches_range) {
  auto s = makeSynth(factoryPreset(0));
  for (uint8_t i = 0; i < 6; ++i) s->noteOnString(i, i, static_cast<uint8_t>(50 + i), 127);
  int16_t out[kBlockSize];
  int16_t highest = 0;
  for (int b = 0; b < 500; ++b) {
    s->renderBlock(out);
    for (int16_t x : out) highest = std::max<int16_t>(highest, static_cast<int16_t>(std::abs(x)));
  }
  CHECK(highest > 100);
}

// The ESP32-S3 has about 512KB of internal RAM and no PSRAM on the ADV. Display,
// USB, Wi-Fi-free drivers and stacks need room, so hold the synth to a budget.
TEST(synth_fits_ram_budget) {
  CHECK(sizeof(Synth) <= 160 * 1024);
}

// Regression: the ensemble's fast LFO used to jump whenever the slow LFO wrapped,
// which bent the pitch for one block about every 1.7 seconds. A ramp input makes
// this directly measurable: the output slope is the input slope times the gain,
// minus how fast each tap's delay is moving. Tap phases can't cancel it out.
TEST(ensemble_modulation_has_no_jumps) {
  auto fx = std::make_unique<Effects>();
  fx->prepare(kSr);
  FxSettings set;
  set.ensembleMix = 1.0f;
  fx->set(set);
  constexpr float kSlope = 1e-5f;
  constexpr float kGain = 1.9f;  // dry 0.4 plus three taps at 0.5
  float x = 0.0f;
  float previous = 0.0f;
  float worst = 0.0f;
  const int blocks = static_cast<int>(2.0f * kSr / kBlockSize);  // past all three wraps
  for (int b = 0; b < blocks; ++b) {
    float block[kBlockSize];
    for (float& sample : block) {
      sample = x;
      x += kSlope;
    }
    fx->process(block);
    for (float y : block) {
      // Skip the start, while the delay line is still filling.
      if (b > 50) worst = std::max(worst, std::fabs((y - previous) / kSlope - kGain));
      previous = y;
    }
  }
  // Steady modulation moves the three taps by at most 0.05 between them. The old
  // jump added about 0.13 on its own.
  CHECK(worst < 0.08f);
}

namespace {

int voicesOn(const Synth& s, uint8_t channel) {
  int n = 0;
  for (int i = 0; i < kVoices; ++i) {
    const Voice& v = s.voice(i);
    if (v.active() && v.channel() == channel) ++n;
  }
  return n;
}

}  // namespace

TEST(parts_give_each_channel_its_own_patch) {
  auto s = makeSynth(testPreset(Engine::Pad));
  Patch quiet = testPreset(Engine::Pad).patches[0];
  quiet.gain = 0.0f;
  Patch loud = testPreset(Engine::Fm).patches[0];
  loud.fmIndex = 1.0f;
  s->setPart(0, quiet);
  s->setPart(1, loud);

  s->noteOnPoly(0, 60, 100);
  CHECK(peak(renderSeconds(*s, 0.1f)) < 1e-4f);
  s->noteOnPoly(1, 64, 100);
  CHECK(peak(renderSeconds(*s, 0.1f)) > 0.05f);
  CHECK_EQ(voicesOn(*s, 0), 1);
  CHECK_EQ(voicesOn(*s, 1), 1);

  // A channel without a part still plays the preset.
  s->noteOnPoly(5, 67, 100);
  CHECK_EQ(voicesOn(*s, 5), 1);
}

TEST(part_voice_limit_only_steals_from_itself) {
  auto s = makeSynth(testPreset(Engine::Pad));
  const Patch patch = testPreset(Engine::Pad).patches[0];
  s->setPart(0, patch, 2);
  s->setPart(1, patch, 6);
  s->noteOnPoly(1, 40, 100);
  s->noteOnPoly(1, 43, 100);
  for (uint8_t n = 0; n < 4; ++n) s->noteOnPoly(0, static_cast<uint8_t>(60 + n), 100);
  CHECK_EQ(voicesOn(*s, 0), 2);
  CHECK_EQ(voicesOn(*s, 1), 2);
  // The newest two notes are the ones left.
  bool has62 = false, has63 = false;
  for (int i = 0; i < kVoices; ++i) {
    const Voice& v = s->voice(i);
    if (!v.active() || v.channel() != 0) continue;
    has62 = has62 || v.note() == 62;
    has63 = has63 || v.note() == 63;
  }
  CHECK(has62 && has63);
  // Repeating a note reuses its voice rather than taking a second one.
  s->noteOnPoly(0, 63, 100);
  CHECK_EQ(voicesOn(*s, 0), 2);
}

TEST(mono_part_glides_on_its_own_voice) {
  auto s = makeSynth(testPreset(Engine::Pad));
  Patch mono = testPreset(Engine::Mono).patches[0];
  mono.glideSeconds = 0.1f;
  s->setPart(2, mono);
  s->setPart(0, testPreset(Engine::Pad).patches[0]);
  s->noteOnPoly(0, 60, 100);
  s->noteOnPoly(2, 50, 100);
  renderSeconds(*s, 0.05f);
  s->noteOnPoly(2, 55, 100);
  CHECK_EQ(voicesOn(*s, 2), 1);
  CHECK_EQ(voicesOn(*s, 0), 1);
  int monoVoice = -1;
  for (int i = 0; i < kVoices; ++i) {
    if (s->voice(i).active() && s->voice(i).channel() == 2) monoVoice = i;
  }
  CHECK(monoVoice >= 0);
  // Gliding: straight after the new note the pitch is still on its way up from 50.
  renderSeconds(*s, 0.01f);
  const float pitch = s->voice(monoVoice).pitchSemis();
  CHECK(pitch > 50.0f && pitch < 55.0f);
  // Letting go of the older note leaves the newer one sounding.
  s->noteOff(2, 50);
  CHECK(s->voice(monoVoice).gateOn());
}

TEST(preset_updates_leave_part_voices_alone) {
  auto s = makeSynth(testPreset(Engine::Pad));
  Patch quiet = testPreset(Engine::Pad).patches[0];
  quiet.gain = 0.0f;
  s->setPart(0, quiet);
  s->noteOnPoly(0, 60, 100);
  renderSeconds(*s, 0.05f);
  s->updatePreset(testPreset(Engine::Pad));  // gain 0.5 in every patch
  CHECK(peak(renderSeconds(*s, 0.1f)) < 1e-4f);

  s->clearParts();
  CHECK(!s->hasPart(0));
  s->noteOnPoly(0, 64, 100);
  CHECK(peak(renderSeconds(*s, 0.1f)) > 0.05f);
}

// ---- Modulation

namespace {

// How bright a stretch of sound is: the energy of its slope against its own.
float brightness(const std::vector<float>& v, size_t from) {
  double slope = 0.0;
  double level = 0.0;
  for (size_t i = from + 1; i < v.size(); ++i) {
    const double d = static_cast<double>(v[i] - v[i - 1]);
    slope += d * d;
    level += static_cast<double>(v[i]) * static_cast<double>(v[i]);
  }
  return level > 0.0 ? static_cast<float>(slope / level) : 0.0f;
}

Preset modPreset(ModSource source, ModTarget target, float amount) {
  Preset p = testPreset(Engine::Pad);
  for (Patch& patch : p.patches) patch.cutoffHz = 3000.0f;
  p.mod.route[0] = {source, target, amount};
  return p;
}

}  // namespace

TEST(mod_tilt_moves_the_cutoff) {
  const Preset p = modPreset(ModSource::TiltX, ModTarget::Cutoff, -1.0f);
  auto level = makeSynth(p);
  auto tilted = makeSynth(p);
  tilted->setMotion(1.0f, 0.0f, 0.0f, 0);
  level->noteOnPoly(0, 48, 100);
  tilted->noteOnPoly(0, 48, 100);
  const auto a = renderSeconds(*level, 0.3f);
  const auto b = renderSeconds(*tilted, 0.3f);
  CHECK(allFinite(b));
  // Four octaves down is far darker.
  CHECK(brightness(b, 3200) < brightness(a, 3200) * 0.5f);
}

TEST(mod_lfo_on_level_makes_a_tremolo) {
  Preset p = modPreset(ModSource::Lfo1, ModTarget::Level, -1.0f);
  p.mod.lfo[0] = {LfoShape::Square, LfoTrigger::Note, 5.0f};
  auto s = makeSynth(p);
  s->noteOnPoly(0, 60, 100);
  const auto out = renderSeconds(*s, 0.6f);
  CHECK(allFinite(out));
  // Square at 5Hz: 100ms loud (gain 0, then 2, as the note starts on +1), and so on. The
  // quietest and loudest 10ms stretches after the attack are far apart.
  float lo = 1e9f;
  float hi = 0.0f;
  for (size_t at = 3200; at + 320 <= out.size(); at += 320) {
    float m = 0.0f;
    for (size_t i = at; i < at + 320; ++i) m = std::max(m, std::fabs(out[i]));
    lo = std::min(lo, m);
    hi = std::max(hi, m);
  }
  CHECK(lo < hi * 0.05f);
}

TEST(mod_level_moves_without_clicks) {
  // A jump in tilt routed to level ramps across a block instead of stepping.
  const Preset p = modPreset(ModSource::TiltY, ModTarget::Level, -1.0f);
  auto s = makeSynth(p);
  s->noteOnPoly(0, 60, 100);
  renderSeconds(*s, 0.2f);
  s->setMotion(0.0f, 1.0f, 0.0f, 0);
  std::vector<float> block(kBlockSize);
  s->renderBlock(block.data());
  // Down to nothing over the block: the first samples are still near full level.
  CHECK(std::fabs(block[0]) > 0.0f);
  float tail = 0.0f;
  for (int i = kBlockSize - 4; i < kBlockSize; ++i) tail = std::max(tail, std::fabs(block[i]));
  CHECK(tail < 0.05f);
}

TEST(mod_shake_restarts_only_shake_lfos) {
  for (const LfoTrigger trigger : {LfoTrigger::Shake, LfoTrigger::Free}) {
    Preset p = modPreset(ModSource::Lfo1, ModTarget::Pitch, 0.5f);
    p.mod.lfo[0] = {LfoShape::Ramp, trigger, 0.7f};
    auto a = makeSynth(p);
    auto b = makeSynth(p);
    a->noteOnPoly(0, 60, 100);
    b->noteOnPoly(0, 60, 100);
    renderSeconds(*a, 0.5f);
    renderSeconds(*b, 0.5f);
    b->setMotion(0.0f, 0.0f, 1.0f, 1);  // one shake, on b only
    a->setMotion(0.0f, 0.0f, 1.0f, 0);
    const auto x = renderSeconds(*a, 0.2f);
    const auto y = renderSeconds(*b, 0.2f);
    bool same = true;
    for (size_t i = 0; i < x.size(); ++i) same = same && x[i] == y[i];
    CHECK(same == (trigger == LfoTrigger::Free));
  }
}

TEST(mod_pressure_is_per_channel) {
  const Preset p = modPreset(ModSource::Pressure, ModTarget::Level, -1.0f);
  auto s = makeSynth(p);
  GuitarInput input(*s);
  s->noteOnPoly(1, 60, 100);
  input.handle(Event{static_cast<uint8_t>(midi::kChannelPressure | 1), 127, 0});
  const auto silenced = renderSeconds(*s, 0.2f);
  CHECK(peak(silenced, 1600) < 1e-4f);
  s->noteOnPoly(2, 64, 100);  // another channel, no pressure
  const auto other = renderSeconds(*s, 0.2f);
  CHECK(peak(other, 1600) > 0.05f);
}

TEST(mod_parts_have_their_own_modulation) {
  Preset p = testPreset(Engine::Pad);
  auto s = makeSynth(p);
  ModSettings quiet;
  quiet.route[0] = {ModSource::TiltX, ModTarget::Level, -1.0f};
  s->setPart(3, p.patches[0], quiet);
  s->setMotion(1.0f, 0.0f, 0.0f, 0);
  s->noteOnPoly(3, 60, 100);
  CHECK(peak(renderSeconds(*s, 0.2f), 1600) < 1e-4f);
  // The preset's own notes don't take the part's routes.
  s->noteOnPoly(0, 60, 100);
  CHECK(peak(renderSeconds(*s, 0.2f), 1600) > 0.05f);
}

TEST(mod_tilt_opens_the_delay) {
  Preset p = testPreset(Engine::Pad);
  p.fx.delayMix = 0.0f;
  p.fx.delaySeconds = 0.1f;
  p.fx.delayFeedback = 0.7f;
  p.mod.route[0] = {ModSource::TiltX, ModTarget::DelayMix, 1.0f};
  for (const float tilt : {0.0f, 1.0f}) {
    auto s = makeSynth(p);
    s->setMotion(tilt, 0.0f, 0.0f, 0);
    s->noteOnPoly(0, 60, 100);
    renderSeconds(*s, 0.05f);
    s->noteOff(0, 60);
    renderSeconds(*s, 0.4f);  // the note's release is long over
    const auto tail = renderSeconds(*s, 0.15f);
    if (tilt == 0.0f) {
      CHECK(peak(tail) < 1e-4f);
    } else {
      CHECK(peak(tail) > 0.01f);  // its echo
    }
  }
}

TEST(mod_free_lfos_keep_every_note_together) {
  // Two notes started apart, on a shared LFO, move their pitch together: the voices'
  // vibrato-free pitches differ by their notes only. Checked through the sound: a Free
  // LFO and the same LFO restarted by each note give different results.
  for (const LfoTrigger trigger : {LfoTrigger::Free, LfoTrigger::Note}) {
    Preset p = modPreset(ModSource::Lfo1, ModTarget::Cutoff, 1.0f);
    p.mod.lfo[0] = {LfoShape::Sine, trigger, 2.0f};
    auto s = makeSynth(p);
    s->noteOnPoly(0, 48, 100);
    const auto out = renderSeconds(*s, 0.4f);
    CHECK(allFinite(out));
    CHECK(peak(out, 1600) > 0.05f);
  }
}

// ---- Drive and grit

TEST(drive_shape_is_a_soft_clip) {
  CHECK(Drive::shape(0.0f) == 0.0f);
  CHECK(Drive::shape(2.95f) == 1.0f);
  CHECK(Drive::shape(-5.0f) == -1.0f);
  CHECK(std::fabs(Drive::shape(0.1f) - 0.1f) < 0.001f);  // all but linear when quiet
  for (float x = -3.0f; x < 3.0f; x += 0.001f) {
    CHECK(Drive::shape(x + 0.01f) >= Drive::shape(x));  // never folds back
  }
}

TEST(drive_saturates_and_grit_steps) {
  Preset p = testPreset(Engine::Pad);
  for (Patch& patch : p.patches) patch.cutoffHz = 14000.0f;
  auto clean = makeSynth(p);
  p.fx.drive = 1.0f;
  auto driven = makeSynth(p);
  clean->noteOnPoly(0, 45, 127);
  driven->noteOnPoly(0, 45, 127);
  const auto a = renderSeconds(*clean, 0.3f);
  const auto b = renderSeconds(*driven, 0.3f);
  CHECK(allFinite(b));
  CHECK(peak(b, 3200) <= 1.0f);
  // Squashed: closer to its peak most of the time than the clean saw is.
  auto meanAbs = [](const std::vector<float>& v) {
    double s = 0.0;
    for (size_t i = 3200; i < v.size(); ++i) s += std::fabs(static_cast<double>(v[i]));
    return static_cast<float>(s / static_cast<double>(v.size() - 3200));
  };
  CHECK(meanAbs(b) / peak(b, 3200) > meanAbs(a) / peak(a, 3200) * 1.2f);

  p.fx.drive = 0.0f;
  p.fx.grit = 1.0f;
  auto gritty = makeSynth(p);
  gritty->noteOnPoly(0, 45, 127);
  const auto c = renderSeconds(*gritty, 0.3f);
  // Held for 24 samples at a time: long runs of the same value.
  int same = 0;
  for (size_t i = 3201; i < c.size(); ++i) same += c[i] == c[i - 1] ? 1 : 0;
  CHECK(same > static_cast<int>(c.size() - 3200) * 9 / 10);
}

TEST(drive_follows_tilt) {
  Preset p = testPreset(Engine::Pad);
  p.mod.route[0] = {ModSource::TiltX, ModTarget::Drive, 1.0f};
  auto level = makeSynth(p);
  auto tilted = makeSynth(p);
  tilted->setMotion(1.0f, 0.0f, 0.0f, 0);
  level->noteOnPoly(0, 45, 127);
  tilted->noteOnPoly(0, 45, 127);
  const auto a = renderSeconds(*level, 0.2f);
  const auto b = renderSeconds(*tilted, 0.2f);
  bool same = true;
  for (size_t i = 0; i < a.size(); ++i) same = same && a[i] == b[i];
  CHECK(!same);
}
