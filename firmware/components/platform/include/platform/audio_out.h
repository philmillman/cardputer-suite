#pragma once
#include <atomic>
#include <cstdint>

#include "driver/i2s_std.h"
#include "esp_err.h"

namespace platform {

// I2S output to the ES8311 codec. The codec has one DAC, and the schematic feeds
// the same signal to both sides of the jack, so the API takes mono samples.
class AudioOut {
 public:
  static constexpr uint32_t kSampleRate = 32000;
  static constexpr int kBlockFrames = 64;
  // Three blocks of DMA is up to 6ms of output buffering. Fewer is lower latency
  // but less tolerant of a late block.
  static constexpr int kDmaBlocks = 3;

  esp_err_t begin();
  // Blocks until DMA has room for kBlockFrames samples.
  void write(const int16_t* mono);
  // 0xBF is 0dB and 0xFF is +32dB. Each step is 0.5dB.
  esp_err_t setVolumeRegister(uint8_t value);
  uint32_t underruns() const { return underruns_.load(std::memory_order_relaxed); }
  void resetUnderruns() { underruns_.store(0, std::memory_order_relaxed); }

 private:
  static bool onUnderrun(i2s_chan_handle_t, i2s_event_data_t*, void* self);

  i2s_chan_handle_t channel_ = nullptr;
  void* codec_ = nullptr;
  std::atomic<uint32_t> underruns_{0};
};

}  // namespace platform
