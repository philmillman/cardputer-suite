#include "sistra/capture.h"

namespace sistra {

void Capture::arm(RecordSource source, float threshold) {
  if (state() == State::Recording || state() == State::Stopping) return;
  source_.store(source, std::memory_order_relaxed);
  threshold_ = threshold;
  frames_.store(0, std::memory_order_relaxed);
  overflowed_.store(false, std::memory_order_relaxed);
  tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release);
  state_.store(threshold > 0.0f ? State::Armed : State::Recording, std::memory_order_release);
}

void Capture::stop() {
  const State s = state();
  if (s == State::Armed) {
    state_.store(State::Idle, std::memory_order_release);
  } else if (s == State::Recording) {
    state_.store(State::Stopping, std::memory_order_release);
  }
}

void Capture::process(const int16_t* mic, const int16_t* out) {
  const int16_t* in = source() == RecordSource::Mic ? mic : out;
  if (!in) return;
  int loud = 0;
  for (int i = 0; i < kBlockFrames; ++i) {
    const int a = in[i] < 0 ? -in[i] : in[i];
    if (a > loud) loud = a;
  }
  if (static_cast<uint32_t>(loud) > peak_.load(std::memory_order_relaxed)) {
    peak_.store(static_cast<uint32_t>(loud), std::memory_order_relaxed);
  }
  State s = state();
  if (s == State::Armed && static_cast<float>(loud) >= threshold_ * 32767.0f) {
    state_.store(State::Recording, std::memory_order_release);
    s = State::Recording;
  }
  if (s != State::Recording) return;
  uint32_t head = head_.load(std::memory_order_relaxed);
  const uint32_t tail = tail_.load(std::memory_order_acquire);
  if (head - tail + kBlockFrames > kRing) {
    overflowed_.store(true, std::memory_order_relaxed);
    return;
  }
  for (int i = 0; i < kBlockFrames; ++i) ring_[(head + i) & (kRing - 1)] = in[i];
  head_.store(head + kBlockFrames, std::memory_order_release);
  const uint32_t total = frames_.load(std::memory_order_relaxed) + kBlockFrames;
  frames_.store(total, std::memory_order_relaxed);
  if (total >= kMaxFrames) state_.store(State::Stopping, std::memory_order_release);
}

int Capture::read(int16_t* out, int max) {
  const uint32_t tail = tail_.load(std::memory_order_relaxed);
  const uint32_t head = head_.load(std::memory_order_acquire);
  int n = static_cast<int>(head - tail);
  if (n > max) n = max;
  for (int i = 0; i < n; ++i) out[i] = ring_[(tail + i) & (kRing - 1)];
  tail_.store(tail + static_cast<uint32_t>(n), std::memory_order_release);
  return n;
}

void Capture::finish() { state_.store(State::Idle, std::memory_order_release); }

float Capture::takePeak() {
  const uint32_t p = peak_.exchange(0, std::memory_order_relaxed);
  return static_cast<float>(p) / 32767.0f;
}

}  // namespace sistra
