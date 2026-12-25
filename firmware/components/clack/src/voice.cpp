#include "clack/voice.h"

namespace clack {
namespace {

constexpr float kToFloat = 1.0f / 32768.0f;
constexpr float kFraction = 1.0f / 65536.0f;
// Three octaves either way. The most a step can be, so a position can't wrap.
constexpr float kMaxSpeed = 8.0f;
constexpr float kMinSpeed = 0.125f;
constexpr uint32_t kMaxFrames = 48000;

}  // namespace

void Voice::start(const Take& take, float speed, float gain, int bus, int offset, uint32_t order) {
  active_ = false;
  if (!take.data || take.frames < 2) return;
  if (speed > kMaxSpeed) speed = kMaxSpeed;
  if (speed < kMinSpeed) speed = kMinSpeed;
  data_ = take.data;
  position_ = 0;
  // Playing reads the frame after its position too, so it stops one short.
  end_ = ((take.frames < kMaxFrames ? take.frames : kMaxFrames) - 1) << 16;
  step_ = static_cast<uint32_t>(speed * 65536.0f);
  gain_ = gain * kToFloat;
  bus_ = static_cast<uint8_t>(bus);
  offset_ = static_cast<int16_t>(offset < 0 ? 0 : (offset >= kBlockFrames ? kBlockFrames - 1 : offset));
  order_ = order;
  fading_ = false;
  active_ = true;
}

void Voice::fade() { fading_ = true; }

void Voice::render(float* out) {
  if (!active_) return;
  const int16_t* const data = data_;
  const uint32_t step = step_;
  const float gain = gain_;
  uint32_t position = position_;
  int n = offset_;
  offset_ = 0;
  // How many frames are left, so the loop has nothing to check.
  const uint32_t left = (end_ - position + step - 1) / step;
  int stop = kBlockFrames;
  if (left < static_cast<uint32_t>(kBlockFrames - n)) stop = n + static_cast<int>(left);
  if (fading_) {
    const float down = 1.0f / static_cast<float>(kBlockFrames);
    float level = static_cast<float>(kBlockFrames - n) * down;
    for (; n < stop; ++n) {
      const uint32_t i = position >> 16;
      const float a = static_cast<float>(data[i]);
      const float b = static_cast<float>(data[i + 1]);
      out[n] += (a + (b - a) * static_cast<float>(position & 0xFFFF) * kFraction) * gain * level;
      level -= down;
      position += step;
    }
    active_ = false;
    return;
  }
  for (; n < stop; ++n) {
    const uint32_t i = position >> 16;
    const float a = static_cast<float>(data[i]);
    const float b = static_cast<float>(data[i + 1]);
    out[n] += (a + (b - a) * static_cast<float>(position & 0xFFFF) * kFraction) * gain;
    position += step;
  }
  position_ = position;
  if (position >= end_) active_ = false;
}

}  // namespace clack
