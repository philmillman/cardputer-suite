#pragma once
#include <atomic>
#include <cstdint>

#include "sistra/audio.h"

namespace sistra {

enum class RecordSource : uint8_t { Mic, Output };

// Recording, between the audio task, which fills it a block at a time, and the worker,
// which empties it to a WAV on the SD card. Half a second of buffer covers the card being
// slow for a moment.
class Capture {
 public:
  static constexpr int kRing = 16384;  // frames, a power of two
  static constexpr uint32_t kMaxFrames = 60u * kSampleRate;

  enum class State : uint8_t { Idle, Armed, Recording, Stopping };

  // From the UI: wait for sound over `threshold` (0..1), or start at once with 0.
  void arm(RecordSource source, float threshold);
  // From the UI: finish. The worker writes out what's left.
  void stop();

  // From the audio task, after each block: the mic's block (or null) and the output's.
  void process(const int16_t* mic, const int16_t* out);

  // From the worker: up to `max` frames, oldest first.
  int read(int16_t* out, int max);
  // The worker has written everything; ready for the next.
  void finish();

  State state() const { return state_.load(std::memory_order_acquire); }
  RecordSource source() const { return source_.load(std::memory_order_relaxed); }
  // Picks what the meter shows when not recording.
  void listen(RecordSource source) { source_.store(source, std::memory_order_relaxed); }
  uint32_t frames() const { return frames_.load(std::memory_order_relaxed); }
  // The loudest frame of the chosen source since the last call, 0..1.
  float takePeak();
  // True if the worker fell so far behind that frames were lost.
  bool overflowed() const { return overflowed_.load(std::memory_order_relaxed); }

 private:
  int16_t ring_[kRing];
  std::atomic<uint32_t> head_{0};  // written by the audio task
  std::atomic<uint32_t> tail_{0};  // read by the worker
  std::atomic<State> state_{State::Idle};
  std::atomic<RecordSource> source_{RecordSource::Mic};
  std::atomic<uint32_t> frames_{0};
  std::atomic<uint32_t> peak_{0};  // in 1/32768
  std::atomic<bool> overflowed_{false};
  float threshold_ = 0.0f;
};

}  // namespace sistra
