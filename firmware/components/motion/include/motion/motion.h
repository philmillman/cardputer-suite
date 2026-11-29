#pragma once
#include <cstdint>

// The board's motion, from the BMI270: how far it's tilted, and shakes. Pure maths, so the
// desktop tests run it; the firmware's poll task feeds it readings and publishes the result
// for the audio and sequencer tasks.
namespace motion {

// One reading, in the board's frame: x to the right of the screen, y towards its top edge,
// z out of the screen. Accel in g, gyro in degrees a second. Lying flat, accel is (0, 0, 1).
struct Reading {
  float ax = 0.0f;
  float ay = 0.0f;
  float az = 1.0f;
  float gx = 0.0f;
  float gy = 0.0f;
  float gz = 0.0f;
};

// What the rest of the firmware sees.
struct Snapshot {
  bool present = false;  // false when there's no IMU: everything reads 0
  float tiltX = 0.0f;    // -1..1, right edge down is +
  float tiltY = 0.0f;    // -1..1, top edge down (away from you) is +
  float shake = 0.0f;    // 0..1, jumps up on a shake and dies away
  uint32_t shakes = 0;   // counts shakes, for anything a shake triggers
};

class Tracker {
 public:
  // Tilt reaches -1 or 1 this far from level.
  static constexpr float kRangeDegrees = 40.0f;
  // Tilt reads 0 within this of level, so a board held still doesn't drift.
  static constexpr float kDeadZoneDegrees = 3.0f;
  // A shake counts again only after this long.
  static constexpr float kRefractorySeconds = 0.25f;

  // `dt` is the time since the last reading, in seconds.
  void update(const Reading& reading, float dt);

  float tiltX() const { return tiltX_; }
  float tiltY() const { return tiltY_; }
  float shake() const { return shake_; }
  uint32_t shakes() const { return shakes_; }
  // Degrees from level, before the dead zone and the range: for showing on screen.
  float rollDegrees() const { return roll_ - offsetRoll_; }
  float pitchDegrees() const { return pitch_ - offsetPitch_; }

  // Takes the way the board is held now as level.
  void level();
  float offsetRoll() const { return offsetRoll_; }
  float offsetPitch() const { return offsetPitch_; }
  void setOffset(float roll, float pitch);

 private:
  bool started_ = false;
  float ax_ = 0.0f, ay_ = 0.0f, az_ = 1.0f;  // gravity, low-passed
  float roll_ = 0.0f;
  float pitch_ = 0.0f;
  float offsetRoll_ = 0.0f;
  float offsetPitch_ = 0.0f;
  float tiltX_ = 0.0f;
  float tiltY_ = 0.0f;
  float shake_ = 0.0f;
  float sinceShake_ = 1.0f;
  bool shaking_ = false;
  uint32_t shakes_ = 0;
};

// -1..1 from degrees off level, with the dead zone.
float tiltFromDegrees(float degrees);

// The latest values, written by one task and read by any, without locks.
void publish(const Snapshot& snapshot);
Snapshot current();

}  // namespace motion
