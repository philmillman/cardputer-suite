#include "sistra_bench.h"

// Only the sistra-bench build has it; the others don't pay for its buffer.
#ifdef SISTRA_BENCH

#include <cstdint>

#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sistra/adpcm.h"
#include "sistra/backend.h"

namespace sistra_fw {
namespace {

constexpr const char* kTag = "bench";
constexpr uint32_t kCyclesPerBlock = 240000000 / sistra::kSampleRate * sistra::kBlockFrames;
constexpr int kBlocks = 1000;  // 2s of sound per load

// For a board whose pool has nothing a load needs, a sample in RAM: a fifth of a second of a
// 160Hz sawtooth, or about 0.8s of ADPCM coded from the pool's first sample (or the
// sawtooth). RAM costs less than the pool's flash would, so these read a little low.
// Smaller than it was before modulation, which left the bench build's static RAM 3KB
// short.
constexpr int kScratchFrames = 6400;
union Scratch {
  int16_t pcm[kScratchFrames];
  uint8_t coded[96 * sistra::adpcm::kBlockBytes];  // 24576 frames
};
Scratch gScratch;
uint32_t gCodedFrames = 0;

struct Load {
  const char* name;
  int voices;
  sistra::FilterType filter;  // kCount: a mix of the three
  float pitch;                // 0: spread from 0.5 to 2
  bool reverse;               // half of them
  bool sends;
  bool adpcm;
  bool modulated = false;  // an LFO on the cutoff and tilt on the pitch, on every voice
};

constexpr Load kLoads[] = {
    {"effects only", 0, sistra::FilterType::Off, 1.0f, false, true, false},
    {"8 voices", 8, sistra::FilterType::Off, 1.0f, false, true, false},
    {"24 voices", 24, sistra::FilterType::Off, 1.0f, false, true, false},
    {"24 voices, no sends", 24, sistra::FilterType::Off, 1.0f, false, false, false},
    {"24 voices, low-pass", 24, sistra::FilterType::LowPass, 1.0f, false, true, false},
    {"24 voices, mixed", 24, sistra::FilterType::kCount, 0.0f, true, true, false},
    {"24 voices, 2 octaves up", 24, sistra::FilterType::Off, 4.0f, false, true, false},
    {"ADPCM 24 voices", 24, sistra::FilterType::Off, 1.0f, false, true, true},
    {"ADPCM 24, low-pass", 24, sistra::FilterType::LowPass, 1.0f, false, true, true},
    {"ADPCM 24, mixed", 24, sistra::FilterType::kCount, 0.0f, true, true, true},
    {"ADPCM 24, 2 octaves up", 24, sistra::FilterType::Off, 4.0f, false, true, true},
    {"24 voices, mixed, mod", 24, sistra::FilterType::kCount, 0.0f, true, true, false, true},
    {"ADPCM 24, mixed, mod", 24, sistra::FilterType::kCount, 0.0f, true, true, true, true},
};

void fillSaw() {
  for (int i = 0; i < kScratchFrames; ++i) {
    gScratch.pcm[i] = static_cast<int16_t>((i * 1200) % 24000 - 12000);
  }
}

// The pool's nth ADPCM sample, or nth 16-bit one; with nth -1, how many there are.
int entries(const sistra::Pool& pool, bool adpcm, int nth) {
  int seen = 0;
  for (int i = 0; i < pool.count(); ++i) {
    if (sistra::poolAdpcm(pool.entry(i).rate) != adpcm) continue;
    if (nth >= 0 && seen == nth) return i;
    ++seen;
  }
  return nth >= 0 ? -1 : seen;
}

// Codes the scratch sample from the pool's first sample, or the sawtooth.
void fillCoded(const sistra::Pool& pool) {
  int16_t frames[sistra::adpcm::kBlockFrames];
  const int blocks = static_cast<int>(sizeof(gScratch.coded) / sistra::adpcm::kBlockBytes);
  const sistra::SampleRef source =
      entries(pool, false, -1) ? sistra::sampleRef(pool, entries(pool, false, 0)) : sistra::SampleRef{};
  int index = 0;
  gCodedFrames = 0;
  for (int b = 0; b < blocks; ++b) {
    const uint32_t at = static_cast<uint32_t>(b) * sistra::adpcm::kBlockFrames;
    if (source.loaded() && at + sistra::adpcm::kBlockFrames > source.frames) break;
    for (int i = 0; i < sistra::adpcm::kBlockFrames; ++i) {
      frames[i] = static_cast<int16_t>(((at + static_cast<uint32_t>(i)) * 1200) % 24000 - 12000);
    }
    if (source.loaded()) sistra::readFrames(source, at, sistra::adpcm::kBlockFrames, frames);
    sistra::adpcm::encodeBlock(frames, sistra::adpcm::kBlockFrames, index,
                               gScratch.coded + b * sistra::adpcm::kBlockBytes);
    gCodedFrames = at + sistra::adpcm::kBlockFrames;
  }
}

sistra::SampleRef sampleFor(const sistra::Pool& pool, int voice, bool adpcm) {
  sistra::SampleRef r;
  const int have = entries(pool, adpcm, -1);
  if (have > 0) return sistra::sampleRef(pool, entries(pool, adpcm, voice % have));
  if (adpcm) {
    r.blocks = gScratch.coded;
    r.frames = gCodedFrames;
  } else {
    r.data = gScratch.pcm;
    r.frames = kScratchFrames;
  }
  return r;
}

void run(sistra::Engine& engine, const sistra::Pool& pool, const Load& load) {
  // The scratch sample this load reads, if it needs one.
  if (entries(pool, load.adpcm, -1) == 0) {
    if (load.adpcm) {
      fillCoded(pool);
    } else {
      fillSaw();
    }
  }
  engine.prepare();
  for (int t = 0; t < sistra::kTracks; ++t) {
    engine.setTrackLfo(t, sistra::LfoShape::Sine, sistra::LfoTrigger::Free, 0.0f);
  }
  engine.setMotion(load.modulated ? 0.3f : 0.0f, 0.0f);
  sistra::FxParams fx;
  if (!load.sends) {
    fx.delayReturn = 0.0f;
    fx.reverbReturn = 0.0f;
  }
  engine.setFx(fx);
  for (int v = 0; v < load.voices; ++v) {
    sistra::VoiceParams p;
    p.sample = sampleFor(pool, v, load.adpcm);
    p.loopMode = sistra::LoopMode::Forward;
    p.oneShot = false;
    // Spread through each sample, so the voices read different parts of the flash.
    p.start = static_cast<float>(v % 6) / 8.0f;
    p.pitch = load.pitch > 0.0f ? load.pitch : 0.5f + 1.5f * static_cast<float>(v) / 23.0f;
    p.reverse = load.reverse && v % 2;
    const sistra::FilterType kinds[] = {sistra::FilterType::LowPass,
                                        sistra::FilterType::HighPass,
                                        sistra::FilterType::BandPass};
    p.filter = load.filter == sistra::FilterType::kCount ? kinds[v % 3] : load.filter;
    p.cutoffHz = 2000.0f;
    p.resonance = 0.4f;
    p.delaySend = load.sends ? 0.3f : 0.0f;
    p.reverbSend = load.sends ? 0.3f : 0.0f;
    if (load.modulated) {
      // Half on the track's shared LFO, half each with its own, so both paths are timed;
      // the cutoff moves every block, which is the worst case for its tan().
      p.mod.lfoTarget = sistra::ModTarget::Cutoff;
      p.mod.lfoDepth = 50;
      p.mod.shape = sistra::LfoShape::Sine;
      p.mod.trigger = v % 2 ? sistra::LfoTrigger::Hit : sistra::LfoTrigger::Free;
      p.mod.lfoCentiHz = 300;
      p.mod.tiltXTarget = sistra::ModTarget::Pitch;
      p.mod.tiltXDepth = 10;
      engine.setTrackLfo(v % sistra::kTracks, sistra::LfoShape::Sine, sistra::LfoTrigger::Free,
                         3.0f);
    }
    engine.noteOn(v % sistra::kTracks, p, static_cast<uint8_t>(40 + v), 0, 0, 2);
  }
  float out[sistra::kBlockFrames];
  uint64_t total = 0;
  uint32_t peak = 0;
  int peakAt = 0;
  int over = 0;  // blocks over 80%
  for (int b = 0; b < kBlocks; ++b) {
    const uint32_t start = esp_cpu_get_cycle_count();
    engine.render(out);
    const uint32_t cycles = esp_cpu_get_cycle_count() - start;
    total += cycles;
    if (cycles > peak) {
      peak = cycles;
      peakAt = b;
    }
    if (cycles > kCyclesPerBlock * 8 / 10) ++over;
  }
  const uint32_t average = static_cast<uint32_t>(total / kBlocks);
  ESP_LOGI(kTag, "%-24s %2d voices  average %3lu%%  peak %3lu%% in block %d, %d over 80%%",
           load.name, engine.activeVoices(),
           static_cast<unsigned long>(average * 100 / kCyclesPerBlock),
           static_cast<unsigned long>(peak * 100 / kCyclesPerBlock), peakAt, over);
}

}  // namespace

void benchEngine(sistra::Engine& engine, const sistra::Pool& pool) {
  // The serial port only comes up some seconds after a reset, so a monitor has time to
  // open it before anything is logged.
  vTaskDelay(pdMS_TO_TICKS(15000));
  const int pcm = entries(pool, false, -1);
  const int coded = entries(pool, true, -1);
  ESP_LOGI(kTag, "pool: %d 16-bit samples%s, %d ADPCM%s; free heap %u, internal %u", pcm,
           pcm ? "" : " (using a RAM ramp)", coded, coded ? "" : " (using a RAM copy)",
           static_cast<unsigned>(esp_get_free_heap_size()),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
  for (int round = 1; round <= 2; ++round) {
    ESP_LOGI(kTag, "round %d", round);
    for (const Load& load : kLoads) {
      run(engine, pool, load);
      // So the idle task runs, the watchdog stays quiet, and the line goes out.
      vTaskDelay(pdMS_TO_TICKS(20));
    }
  }
  ESP_LOGI(kTag, "done");
  engine.prepare();
}

}  // namespace sistra_fw

#endif  // SISTRA_BENCH
