#pragma once
#include <cstdint>

// The IMU's poll task, shared by Bay Mud, Sistra Cardputer and the bring-up build. It reads
// the BMI270 at 100Hz on core 0, runs motion::Tracker and publishes what it finds through
// motion::publish(), where the audio and sequencer tasks read it.
namespace app {

// Starts the IMU and its task. False when there's no IMU: motion::current() then reads
// not present, and every motion source stays at 0.
bool motionBegin();

// For the System page.
struct MotionStatus {
  bool present = false;
  float rollDegrees = 0.0f;  // from level
  float pitchDegrees = 0.0f;
  float tiltX = 0.0f;
  float tiltY = 0.0f;
  float shake = 0.0f;
  uint32_t shakes = 0;
  float ax = 0.0f, ay = 0.0f, az = 0.0f;  // the last reading, in g, for bring-up
};
MotionStatus motionStatus();

// Takes the way the board is held now as level, and keeps it for the next start.
void motionLevel();

}  // namespace app
