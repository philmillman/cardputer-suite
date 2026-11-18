#include "sistra_engine.h"

#include <atomic>

#include "esp_cpu.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi/spsc_queue.h"

namespace sistra_fw {
namespace {

constexpr uint32_t kCpuHz = 240000000;
constexpr uint32_t kCyclesPerBlock =
    kCpuHz / platform::AudioOut::kSampleRate * platform::AudioOut::kBlockFrames;

using EventQueue = midi::SpscQueue<midi::Event, 128>;
EventQueue gUsbToAudio;

platform::AudioOut gAudio;
TaskHandle_t gAudioTask = nullptr;
std::atomic<uint32_t> gUsbEvents{0};
std::atomic<uint32_t> gPeakCycles{0};
std::atomic<uint32_t> gAverageCycles{0};
std::atomic<int> gActiveVoices{0};

void audioTask(void*) {
  int16_t block[platform::AudioOut::kBlockFrames] = {};
  uint32_t peak = 0;
  uint64_t total = 0;
  uint32_t blocks = 0;
  uint32_t blocksWritten = 0;
  for (;;) {
    midi::Event e;
    while (gUsbToAudio.pop(e)) {
    }
    const uint32_t start = esp_cpu_get_cycle_count();
    for (int i = 0; i < platform::AudioOut::kBlockFrames; ++i) block[i] = 0;
    const uint32_t cycles = esp_cpu_get_cycle_count() - start;

    gAudio.write(block);
    // I2S starts before the first block exists, so its empty start-up isn't a dropout.
    if (blocksWritten < platform::AudioOut::kDmaBlocks + 1 &&
        ++blocksWritten == platform::AudioOut::kDmaBlocks + 1) {
      gAudio.resetUnderruns();
    }
    if (cycles > peak) peak = cycles;
    total += cycles;
    if (++blocks == 500) {  // about once a second
      gPeakCycles.store(peak, std::memory_order_relaxed);
      gAverageCycles.store(static_cast<uint32_t>(total / blocks), std::memory_order_relaxed);
      peak = 0;
      total = 0;
      blocks = 0;
    }
  }
}

}  // namespace

platform::AudioOut& audio() { return gAudio; }

void onUsbMidi(const midi::Event& e, void*) {
  gUsbEvents.fetch_add(1, std::memory_order_relaxed);
  gUsbToAudio.push(e);
}

esp_err_t engineStart() {
  if (xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 20, &gAudioTask, 1) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

EngineStats engineStats() {
  EngineStats s;
  s.audioRunning = gAudioTask != nullptr;
  s.cpuAverage = static_cast<int>(gAverageCycles.load(std::memory_order_relaxed) * 100 /
                                  kCyclesPerBlock);
  s.cpuPeak =
      static_cast<int>(gPeakCycles.load(std::memory_order_relaxed) * 100 / kCyclesPerBlock);
  s.voices = gActiveVoices.load(std::memory_order_relaxed);
  s.usbEvents = gUsbEvents.load(std::memory_order_relaxed);
  s.stackAudio = gAudioTask ? static_cast<int>(uxTaskGetStackHighWaterMark(gAudioTask)) : -1;
  return s;
}

}  // namespace sistra_fw
