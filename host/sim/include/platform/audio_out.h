// The simulator's audio: the same calls as the board's ES8311 codec over I2S, playing
// through the computer's output and recording from its microphone. Replaces
// firmware/components/platform/include/platform/audio_out.h.
#pragma once
#include <atomic>
#include <cstdint>

#include "esp_err.h"

namespace platform {

class AudioOut {
 public:
  static constexpr uint32_t kSampleRate = 32000;
  static constexpr int kBlockFrames = 64;
  static constexpr int kDmaBlocks = 3;

  esp_err_t begin(bool withMic = false);
  // Blocks until there's room, as a full DMA queue does on the board.
  void write(const int16_t* mono);
  // One block from the microphone. Blocks until it's there.
  bool read(int16_t* mono);
  esp_err_t setMicGain(uint8_t analogDb, uint8_t digitalDb);
  bool hasMic() const { return mic_ != 0; }
  // The ES8311's DAC volume register: 0xBF is 0dB, a step is 0.5dB.
  esp_err_t setVolumeRegister(uint8_t value);
  uint32_t underruns() const { return underruns_.load(std::memory_order_relaxed); }
  void resetUnderruns() { underruns_.store(0, std::memory_order_relaxed); }

 private:
  uint32_t out_ = 0;  // SDL audio device ids
  uint32_t mic_ = 0;
  std::atomic<float> gain_{1.0f};
  [[maybe_unused]] std::atomic<float> micGain_{1.0f};
  std::atomic<uint32_t> underruns_{0};
  bool started_ = false;
  int64_t nextUs_ = 0;  // with no sound card, when the next block is due
};

}  // namespace platform
