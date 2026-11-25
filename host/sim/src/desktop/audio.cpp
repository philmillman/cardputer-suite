// The codec, through SDL: the computer's sound card and microphone, at 32kHz.
#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include "esp_log.h"
#include "esp_timer.h"
#include "platform/audio_out.h"
#include "sim/sim.h"

namespace platform {
namespace {
constexpr const char* kTag = "sim";
}  // namespace

namespace {
// Enough queued to ride out the desktop's scheduling without much delay: about 24ms.
constexpr uint32_t kQueueBytes = AudioOut::kBlockFrames * 12 * sizeof(int16_t);
}  // namespace

esp_err_t AudioOut::begin(bool withMic) {
  if (out_) return ESP_OK;
  if (sim::config().mute) return ESP_OK;
  SDL_AudioSpec want = {};
  want.freq = static_cast<int>(kSampleRate);
  want.format = AUDIO_S16SYS;
  want.channels = 1;
  want.samples = 256;
  SDL_AudioSpec have = {};
  out_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
  if (!out_) {
    ESP_LOGE(kTag, "no audio output: %s", SDL_GetError());
    return ESP_ERR_NOT_FOUND;
  }
  SDL_PauseAudioDevice(out_, 0);
  if (withMic && sim::config().mic) {
    mic_ = SDL_OpenAudioDevice(nullptr, 1, &want, &have, 0);
    if (mic_) {
      SDL_PauseAudioDevice(mic_, 0);
    } else {
      ESP_LOGE(kTag, "no microphone: %s", SDL_GetError());
    }
  }
  return ESP_OK;
}

void AudioOut::write(const int16_t* mono) {
  sim::recordAudio(mono, kBlockFrames);
  if (!out_) {
    // No sound card: keep the board's pace anyway, so the tasks run in time. Against the
    // clock, since sleeps run long.
    constexpr int64_t kBlockUs = 1000000LL * kBlockFrames / kSampleRate;
    const int64_t now = esp_timer_get_time();
    if (nextUs_ == 0 || now - nextUs_ > 100000) nextUs_ = now;
    nextUs_ += kBlockUs;
    if (nextUs_ > now) std::this_thread::sleep_for(std::chrono::microseconds(nextUs_ - now));
    return;
  }
  while (SDL_GetQueuedAudioSize(out_) > kQueueBytes) {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  if (started_ && SDL_GetQueuedAudioSize(out_) == 0) {
    underruns_.fetch_add(1, std::memory_order_relaxed);
  }
  started_ = true;
  int16_t block[kBlockFrames];
  const float gain = gain_.load(std::memory_order_relaxed);
  for (int i = 0; i < kBlockFrames; ++i) {
    const float v = static_cast<float>(mono[i]) * gain;
    block[i] = static_cast<int16_t>(std::clamp(v, -32768.0f, 32767.0f));
  }
  SDL_QueueAudio(out_, block, sizeof(block));
}

bool AudioOut::read(int16_t* mono) {
  constexpr uint32_t kBytes = kBlockFrames * sizeof(int16_t);
  if (!mic_) return false;
  while (SDL_GetQueuedAudioSize(mic_) < kBytes) {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  if (SDL_DequeueAudio(mic_, mono, kBytes) != kBytes) return false;
  const float gain = micGain_.load(std::memory_order_relaxed);
  if (gain != 1.0f) {
    for (int i = 0; i < kBlockFrames; ++i) {
      const float v = static_cast<float>(mono[i]) * gain;
      mono[i] = static_cast<int16_t>(std::clamp(v, -32768.0f, 32767.0f));
    }
  }
  return true;
}

esp_err_t AudioOut::setMicGain(uint8_t, uint8_t) {
  // The computer's own input level stands in for the codec's PGA.
  return mic_ ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t AudioOut::setVolumeRegister(uint8_t value) {
  const float db = (static_cast<float>(value) - 191.0f) * 0.5f;
  gain_.store(value == 0 ? 0.0f : std::pow(10.0f, db / 20.0f), std::memory_order_relaxed);
  return out_ ? ESP_OK : ESP_ERR_INVALID_STATE;
}

}  // namespace platform
