#include "motion/motion.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace motion {
namespace {

constexpr float kDegreesPerRadian = 57.29578f;
// Gravity is smoothed over about this long, so the hand's tremor doesn't reach the tilt.
constexpr float kGravitySeconds = 0.06f;
// While the board is jolted further than this from 1g, the accelerometer isn't showing
// gravity, so the tilt holds still.
constexpr float kGravityTolerance = 0.3f;
// Shake strength: turning faster than kGyroFloor degrees a second, or a jolt beyond
// kJoltFloor g, starts it; kGyroSpan and kJoltSpan more reach full strength.
constexpr float kGyroFloor = 200.0f;
constexpr float kGyroSpan = 600.0f;
constexpr float kJoltFloor = 0.4f;
constexpr float kJoltSpan = 1.2f;
// A shake counts when its strength passes kShakeOn, and can count again once it has
// dropped below kShakeOff.
constexpr float kShakeOn = 0.5f;
constexpr float kShakeOff = 0.25f;
// How fast the shake value dies away.
constexpr float kShakeSeconds = 0.3f;

float clamp01(float v) { return std::min(1.0f, std::max(0.0f, v)); }

float angleRoll(float ax, float ay, float az) {
  return std::atan2(-ax, std::sqrt(ay * ay + az * az)) * kDegreesPerRadian;
}

float anglePitch(float ax, float ay, float az) {
  return std::atan2(-ay, std::sqrt(ax * ax + az * az)) * kDegreesPerRadian;
}

}  // namespace

float tiltFromDegrees(float degrees) {
  const float magnitude = std::fabs(degrees) - Tracker::kDeadZoneDegrees;
  if (magnitude <= 0.0f) return 0.0f;
  const float v = std::min(1.0f, magnitude / (Tracker::kRangeDegrees - Tracker::kDeadZoneDegrees));
  return degrees < 0.0f ? -v : v;
}

void Tracker::update(const Reading& r, float dt) {
  if (!(dt > 0.0f)) dt = 0.01f;
  const float g = std::sqrt(r.ax * r.ax + r.ay * r.ay + r.az * r.az);
  const float jolt = std::fabs(g - 1.0f);

  if (!started_) {
    ax_ = r.ax;
    ay_ = r.ay;
    az_ = r.az;
    started_ = true;
  } else if (jolt < kGravityTolerance) {
    const float a = dt / (kGravitySeconds + dt);
    ax_ += (r.ax - ax_) * a;
    ay_ += (r.ay - ay_) * a;
    az_ += (r.az - az_) * a;
  }
  roll_ = angleRoll(ax_, ay_, az_);
  pitch_ = anglePitch(ax_, ay_, az_);
  tiltX_ = tiltFromDegrees(roll_ - offsetRoll_);
  tiltY_ = tiltFromDegrees(pitch_ - offsetPitch_);

  const float spin = std::sqrt(r.gx * r.gx + r.gy * r.gy + r.gz * r.gz);
  const float strength =
      std::max(clamp01((spin - kGyroFloor) / kGyroSpan), clamp01((jolt - kJoltFloor) / kJoltSpan));
  shake_ = std::max(strength, shake_ * std::exp(-dt / kShakeSeconds));
  sinceShake_ += dt;
  if (!shaking_ && strength >= kShakeOn && sinceShake_ >= kRefractorySeconds) {
    shaking_ = true;
    sinceShake_ = 0.0f;
    ++shakes_;
  } else if (shaking_ && strength < kShakeOff) {
    shaking_ = false;
  }
}

void Tracker::level() { setOffset(roll_, pitch_); }

void Tracker::setOffset(float roll, float pitch) {
  offsetRoll_ = std::isfinite(roll) ? std::min(90.0f, std::max(-90.0f, roll)) : 0.0f;
  offsetPitch_ = std::isfinite(pitch) ? std::min(90.0f, std::max(-90.0f, pitch)) : 0.0f;
  tiltX_ = tiltFromDegrees(roll_ - offsetRoll_);
  tiltY_ = tiltFromDegrees(pitch_ - offsetPitch_);
}

// ---- Publishing ----

namespace {

uint32_t bits(float v) {
  uint32_t out;
  std::memcpy(&out, &v, sizeof(out));
  return out;
}

float fromBits(uint32_t v) {
  float out;
  std::memcpy(&out, &v, sizeof(out));
  return out;
}

std::atomic<bool> gPresent{false};
std::atomic<uint32_t> gTiltX{0};
std::atomic<uint32_t> gTiltY{0};
std::atomic<uint32_t> gShake{0};
std::atomic<uint32_t> gShakes{0};

}  // namespace

void publish(const Snapshot& s) {
  gTiltX.store(bits(s.tiltX), std::memory_order_relaxed);
  gTiltY.store(bits(s.tiltY), std::memory_order_relaxed);
  gShake.store(bits(s.shake), std::memory_order_relaxed);
  gShakes.store(s.shakes, std::memory_order_relaxed);
  gPresent.store(s.present, std::memory_order_release);
}

Snapshot current() {
  Snapshot s;
  s.present = gPresent.load(std::memory_order_acquire);
  if (!s.present) return s;
  s.tiltX = fromBits(gTiltX.load(std::memory_order_relaxed));
  s.tiltY = fromBits(gTiltY.load(std::memory_order_relaxed));
  s.shake = fromBits(gShake.load(std::memory_order_relaxed));
  s.shakes = gShakes.load(std::memory_order_relaxed);
  return s;
}

}  // namespace motion
