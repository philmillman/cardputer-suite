// The codec in a browser: two rings in shared memory between the firmware's audio task
// and the page's AudioWorklet (host/sim/web/audio-worklet.js), one for the speaker and
// one for the microphone. The worklet runs at 32kHz, so samples go across as they are.
#include <emscripten.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <thread>

#include "esp_timer.h"
#include "platform/audio_out.h"
#include "sim/sim.h"

namespace {

constexpr uint32_t kRingFrames = 8192;  // a power of two
constexpr uint32_t kRingMask = kRingFrames - 1;

// Laid out for the worklet: the read count, the write count, then the samples.
struct Ring {
  std::atomic<uint32_t> read{0};
  std::atomic<uint32_t> write{0};
  int16_t data[kRingFrames] = {};
};
static_assert(sizeof(std::atomic<uint32_t>) == 4, "the worklet reads these as 32-bit words");

Ring gSpeaker;
Ring gMic;
std::atomic<bool> gSpeakerReady{false};
std::atomic<bool> gMicReady{false};

// About 32ms queued: enough for a browser's audio thread, as little as can be.
constexpr uint32_t kQueuedFrames = 1024;

}  // namespace

extern "C" {
EMSCRIPTEN_KEEPALIVE Ring* sim_speaker_ring() { return &gSpeaker; }
EMSCRIPTEN_KEEPALIVE Ring* sim_mic_ring() { return &gMic; }
// The page calls this once its worklet is running, before starting the firmware.
EMSCRIPTEN_KEEPALIVE void sim_audio_ready(int speaker, int mic) {
  gSpeakerReady.store(speaker != 0);
  gMicReady.store(mic != 0);
}
}

namespace platform {

esp_err_t AudioOut::begin(bool withMic) {
  out_ = gSpeakerReady.load() && !sim::config().mute ? 1 : 0;
  mic_ = withMic && sim::config().mic && gMicReady.load() ? 1 : 0;
  return ESP_OK;
}

void AudioOut::write(const int16_t* mono) {
  sim::recordAudio(mono, kBlockFrames);
  if (!out_) {
    // No sound: keep the board's pace anyway, so the tasks run in time.
    constexpr int64_t kBlockUs = 1000000LL * kBlockFrames / kSampleRate;
    const int64_t now = esp_timer_get_time();
    if (nextUs_ == 0 || now - nextUs_ > 100000) nextUs_ = now;
    nextUs_ += kBlockUs;
    if (nextUs_ > now) std::this_thread::sleep_for(std::chrono::microseconds(nextUs_ - now));
    return;
  }
  uint32_t write = gSpeaker.write.load(std::memory_order_relaxed);
  while (write - gSpeaker.read.load(std::memory_order_acquire) > kQueuedFrames) {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  if (started_ && write == gSpeaker.read.load(std::memory_order_acquire)) {
    underruns_.fetch_add(1, std::memory_order_relaxed);
  }
  started_ = true;
  const float gain = gain_.load(std::memory_order_relaxed);
  for (int i = 0; i < kBlockFrames; ++i) {
    const float v = static_cast<float>(mono[i]) * gain;
    gSpeaker.data[(write + static_cast<uint32_t>(i)) & kRingMask] =
        static_cast<int16_t>(std::clamp(v, -32768.0f, 32767.0f));
  }
  gSpeaker.write.store(write + kBlockFrames, std::memory_order_release);
}

bool AudioOut::read(int16_t* mono) {
  if (!mic_) return false;
  uint32_t read = gMic.read.load(std::memory_order_relaxed);
  while (gMic.write.load(std::memory_order_acquire) - read < static_cast<uint32_t>(kBlockFrames)) {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  for (int i = 0; i < kBlockFrames; ++i) mono[i] = gMic.data[(read + static_cast<uint32_t>(i)) & kRingMask];
  gMic.read.store(read + kBlockFrames, std::memory_order_release);
  return true;
}

esp_err_t AudioOut::setMicGain(uint8_t, uint8_t) {
  // The browser's own input level stands in for the codec's PGA.
  return mic_ ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t AudioOut::setVolumeRegister(uint8_t value) {
  const float db = (static_cast<float>(value) - 191.0f) * 0.5f;
  gain_.store(value == 0 ? 0.0f : std::pow(10.0f, db / 20.0f), std::memory_order_relaxed);
  return ESP_OK;
}

}  // namespace platform
