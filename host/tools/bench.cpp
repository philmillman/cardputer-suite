// Compares the cost of each engine with all six voices held.
//
// These numbers come from the development machine, so they only show which
// engines cost more relative to each other. The 70% target on core 1 can only
// be measured on the Cardputer itself, in milestone 4.
#include <chrono>
#include <cstdio>
#include <memory>

#include "seq/sequencer.h"
#include "sistra/engine.h"
#include "fake_pool.h"
#include "sistra_kit.h"
#include "synth/guitar_input.h"
#include "synth/synth.h"

using namespace synth;

namespace {

// Four routes on every voice, the most a preset can have, each to a target that costs
// something: the filter, pitch, level and the FM index or detune.
Preset withModulation(Preset p) {
  p.mod.lfo[0] = {LfoShape::Smooth, LfoTrigger::Note, 3.0f};
  p.mod.lfo[1] = {LfoShape::Sine, LfoTrigger::Free, 5.0f};
  p.mod.route[0] = {ModSource::Lfo1, ModTarget::Cutoff, 0.3f};
  p.mod.route[1] = {ModSource::Lfo2, ModTarget::Pitch, 0.01f};
  p.mod.route[2] = {ModSource::TiltX, ModTarget::Level, -0.5f};
  p.mod.route[3] = {ModSource::TiltY, p.patches[0].engine == Engine::Fm ? ModTarget::FmIndex
                                                                         : ModTarget::Detune,
                    0.5f};
  return p;
}

double benchPreset(int index, bool modulated = false, bool driven = false) {
  auto s = std::make_unique<Synth>();
  s->prepare(kDefaultSampleRate);
  Preset preset = modulated ? withModulation(factoryPreset(index)) : factoryPreset(index);
  if (driven) {
    preset.fx.drive = 0.6f;
    preset.fx.grit = 0.3f;
  }
  s->setPreset(preset);
  s->setMotion(0.3f, -0.4f, 0.0f, 0);
  for (uint8_t i = 0; i < kVoices; ++i) {
    s->noteOnString(i, i, static_cast<uint8_t>(40 + i * 5), 100);
  }
  constexpr int kBlocks = 40000;
  float out[kBlockSize];
  float sink = 0.0f;
  const auto start = std::chrono::steady_clock::now();
  for (int b = 0; b < kBlocks; ++b) {
    s->renderBlock(out);
    sink += out[0];
  }
  const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
  const double audioSeconds = static_cast<double>(kBlocks) * kBlockSize / static_cast<double>(kDefaultSampleRate);
  if (sink != sink) std::printf("NaN\n");
  return 100.0 * took.count() / audioSeconds;
}

// Sistra Cardputer's engine with every voice going: drums, filters, both sends.
double benchSistra(bool filtered, bool modulated = false) {
  static RamPoolStorage flash(4 * 1024 * 1024);
  static sistra::Pool pool(flash);
  static bool filled = false;
  if (!filled) {
    pool.mount();
    sistra_kit::fillPool(pool);
    filled = true;
  }
  auto engine = std::make_unique<sistra::Engine>();
  engine->prepare();
  const int pad = pool.findByHash(sistra::hashText("pad.wav"));
  sistra::VoiceParams p;
  p.sample.data = pool.frames(pad);
  p.sample.frames = pool.entry(pad).frames;
  p.loopMode = sistra::LoopMode::Forward;
  p.pitch = 1.3f;
  p.delaySend = 0.3f;
  p.reverbSend = 0.3f;
  if (filtered) {
    p.filter = sistra::FilterType::LowPass;
    p.cutoffHz = 2000.0f;
    p.resonance = 0.4f;
  }
  if (modulated) {
    p.mod.lfoTarget = sistra::ModTarget::Cutoff;
    p.mod.lfoDepth = 50;
    p.mod.lfoCentiHz = 300;
    p.mod.tiltXTarget = sistra::ModTarget::Pitch;
    p.mod.tiltXDepth = 10;
    engine->setMotion(0.3f, 0.0f);
    for (int t = 0; t < sistra::kTracks; ++t) {
      engine->setTrackLfo(t, sistra::LfoShape::Sine, sistra::LfoTrigger::Free, 3.0f);
    }
  }
  for (int v = 0; v < sistra::Engine::kVoices; ++v) {
    p.mod.trigger = v % 2 ? sistra::LfoTrigger::Hit : sistra::LfoTrigger::Free;
    engine->noteOn(v % sistra::kTracks, p, static_cast<uint8_t>(40 + v), 0, 0, 2);
  }
  constexpr int kBlocks = 40000;
  float out[sistra::kBlockFrames];
  float sink = 0.0f;
  const auto start = std::chrono::steady_clock::now();
  for (int b = 0; b < kBlocks; ++b) {
    engine->render(out);
    sink += out[0];
  }
  const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
  const double audioSeconds = static_cast<double>(kBlocks) * sistra::kBlockFrames / 32000.0;
  if (sink != sink) std::printf("NaN\n");
  return 100.0 * took.count() / audioSeconds;
}

}  // namespace

int main() {
  std::printf("Six held voices, percent of real time on this machine (relative only),\n"
              "then with four modulation routes:\n");
  double base = 0.0;
  for (int i = 0; i < kFactoryPresets; ++i) {
    const double pct = benchPreset(i);
    const double modded = benchPreset(i, true);
    if (i == 0) base = pct;
    std::printf("  %-16s %6.2f%%   %.2fx first preset   %6.2f%% modulated (+%.0f%%)\n",
                factoryPreset(i).name, pct, pct / base, modded, 100.0 * (modded / pct - 1.0));
  }
  const double glass = benchPreset(3);
  const double glassDriven = benchPreset(3, false, true);
  std::printf("\n%s with drive and grit: %6.2f%% (+%.0f%%)\n", factoryPreset(3).name, glassDriven,
              100.0 * (glassDriven / glass - 1.0));
  const double sistraPlain = benchSistra(false);
  const double sistraFiltered = benchSistra(true);
  std::printf("\nSistra Cardputer, all %d voices with both sends:\n", sistra::Engine::kVoices);
  std::printf("  no filter        %6.2f%%   %.2fx Bay Mud's first preset\n", sistraPlain,
              sistraPlain / base);
  std::printf("  low-pass on all  %6.2f%%   %.2fx\n", sistraFiltered, sistraFiltered / base);
  const double sistraModulated = benchSistra(true, true);
  std::printf("  and modulated    %6.2f%%   %.2fx   (+%.0f%%)\n", sistraModulated,
              sistraModulated / base, 100.0 * (sistraModulated / sistraFiltered - 1.0));
  std::printf("\nStatic RAM:\n");
  std::printf("  Synth, with effects   %6zu bytes\n", sizeof(Synth));
  std::printf("  Effects alone         %6zu bytes\n", sizeof(Effects));
  std::printf("  seq::Project          %6zu bytes\n", sizeof(seq::Project));
  std::printf("  seq::Sequencer        %6zu bytes\n", sizeof(seq::Sequencer));
  std::printf("  sistra::Engine        %6zu bytes\n", sizeof(sistra::Engine));
  std::printf("  sistra::Pool          %6zu bytes\n", sizeof(sistra::Pool));
  return 0;
}
