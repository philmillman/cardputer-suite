#pragma once
#include <cstdint>

namespace platform {

// One reading from the IMU, in the board's frame: x to the right of the screen, y towards
// its top edge, z out of the screen. Accel in g, gyro in degrees a second.
struct ImuSample {
  float ax = 0.0f;
  float ay = 0.0f;
  float az = 0.0f;
  float gx = 0.0f;
  float gy = 0.0f;
  float gz = 0.0f;
};

// The Cardputer-ADV's BMI270, on the shared I2C bus. It has no interrupt line, so it's
// polled. Accel at ±4g and gyro at ±1000 degrees a second, both at 100Hz.
class Imu {
 public:
  // False when there's no BMI270, or it wouldn't start. Takes about 0.3s, most of it
  // sending the chip its 8KB config.
  bool begin();
  bool present() const { return present_; }
  // False when the read failed. Call from one task only.
  bool read(ImuSample& out);

 private:
  void* dev_ = nullptr;  // i2c_master_dev_handle_t, kept out of this header
  bool present_ = false;
};

}  // namespace platform
