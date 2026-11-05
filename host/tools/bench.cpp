// Compares the cost of each engine with all six voices held.
//
// These numbers come from the development machine, so they only show which
// engines cost more relative to each other. The 70% target on core 1 can only
// be measured on the Cardputer itself, in milestone 4.
#include <chrono>
#include <cstdio>
#include <memory>

#include "seq/sequencer.h"
#include "synth/guitar_input.h"
#include "synth/synth.h"

using namespace synth;

namespace {

double benchPreset(int index) {
  auto s = std::make_unique<Synth>();
  s->prepare(kDefaultSampleRate);
  s->setPreset(factoryPreset(index));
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

}  // namespace

int main() {
  std::printf("Six held voices, percent of real time on this machine (relative only):\n");
  double base = 0.0;
  for (int i = 0; i < kFactoryPresets; ++i) {
    const double pct = benchPreset(i);
    if (i == 0) base = pct;
    std::printf("  %-16s %6.2f%%   %.2fx first preset\n", factoryPreset(i).name, pct, pct / base);
  }
  std::printf("\nStatic RAM:\n");
  std::printf("  Synth, with effects   %6zu bytes\n", sizeof(Synth));
  std::printf("  Effects alone         %6zu bytes\n", sizeof(Effects));
  std::printf("  seq::Project          %6zu bytes\n", sizeof(seq::Project));
  std::printf("  seq::Sequencer        %6zu bytes\n", sizeof(seq::Sequencer));
  return 0;
}
