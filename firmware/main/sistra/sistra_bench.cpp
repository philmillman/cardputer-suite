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
#include "sistra/backend.h"

namespace sistra_fw {
namespace {

constexpr const char* kTag = "bench";
constexpr uint32_t kCyclesPerBlock = 240000000 / sistra::kSampleRate * sistra::kBlockFrames;
constexpr int kBlocks = 1000;  // 2s of sound per load

// A quarter second of a 160Hz sawtooth, for a board whose pool is empty. It's in RAM, so
// it costs less than the pool's flash would.
int16_t gFallback[8000];

struct Load {
  const char* name;
  int voices;
  sistra::FilterType filter;  // kCount: a mix of the three
  float pitch;                // 0: spread from 0.5 to 2
  bool reverse;               // half of them
  bool sends;
};

constexpr Load kLoads[] = {
    {"effects only", 0, sistra::FilterType::Off, 1.0f, false, true},
    {"8 voices", 8, sistra::FilterType::Off, 1.0f, false, true},
    {"24 voices", 24, sistra::FilterType::Off, 1.0f, false, true},
    {"24 voices, no sends", 24, sistra::FilterType::Off, 1.0f, false, false},
    {"24 voices, low-pass", 24, sistra::FilterType::LowPass, 1.0f, false, true},
    {"24 voices, mixed", 24, sistra::FilterType::kCount, 0.0f, true, true},
    {"24 voices, 2 octaves up", 24, sistra::FilterType::Off, 4.0f, false, true},
};

sistra::SampleRef sampleFor(const sistra::Pool& pool, int voice) {
  if (pool.count() == 0) {
    sistra::SampleRef r;
    r.data = gFallback;
    r.frames = sizeof(gFallback) / sizeof(gFallback[0]);
    return r;
  }
  return sistra::sampleRef(pool, voice % pool.count());
}

void run(sistra::Engine& engine, const sistra::Pool& pool, const Load& load) {
  engine.prepare();
  sistra::FxParams fx;
  if (!load.sends) {
    fx.delayReturn = 0.0f;
    fx.reverbReturn = 0.0f;
  }
  engine.setFx(fx);
  for (int v = 0; v < load.voices; ++v) {
    sistra::VoiceParams p;
    p.sample = sampleFor(pool, v);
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
    engine.noteOn(v % sistra::kTracks, p, static_cast<uint8_t>(40 + v), 0, 0, 2);
  }
  float out[sistra::kBlockFrames];
  uint64_t total = 0;
  uint32_t peak = 0;
  for (int b = 0; b < kBlocks; ++b) {
    const uint32_t start = esp_cpu_get_cycle_count();
    engine.render(out);
    const uint32_t cycles = esp_cpu_get_cycle_count() - start;
    total += cycles;
    if (cycles > peak) peak = cycles;
  }
  const uint32_t average = static_cast<uint32_t>(total / kBlocks);
  ESP_LOGI(kTag, "%-24s %2d voices  average %3lu%%  peak %3lu%%  (%lu cycles)", load.name,
           engine.activeVoices(), static_cast<unsigned long>(average * 100 / kCyclesPerBlock),
           static_cast<unsigned long>(peak * 100 / kCyclesPerBlock),
           static_cast<unsigned long>(average));
}

}  // namespace

void benchEngine(sistra::Engine& engine, const sistra::Pool& pool) {
  // The serial port only comes up some seconds after a reset, so a monitor has time to
  // open it before anything is logged.
  vTaskDelay(pdMS_TO_TICKS(15000));
  for (int i = 0; i < static_cast<int>(sizeof(gFallback) / sizeof(gFallback[0])); ++i) {
    gFallback[i] = static_cast<int16_t>((i * 1200) % 24000 - 12000);
  }
  ESP_LOGI(kTag, "pool: %d samples%s; free heap %u, internal %u", pool.count(),
           pool.count() ? "" : " (using a RAM ramp)",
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
