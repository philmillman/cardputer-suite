#include "platform/imu.h"

#include <cstring>

#include "bmi270_config.inl"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/i2c_bus.h"

// The start-up sequence is the datasheet's (BMI270 datasheet 4.3, "Initialization") and
// Bosch's Sensor API, as M5Unified's BMI270 driver (MIT) does it too, with the sensors'
// rates and ranges set rather than left at the chip's defaults.
namespace platform {
namespace {

constexpr const char* kTag = "imu";
constexpr int kI2cTimeoutMs = 50;
constexpr uint8_t kAddresses[] = {0x69, 0x68};  // SDO high, then low; M5Unified's order

constexpr uint8_t kRegChipId = 0x00;
constexpr uint8_t kRegAccelX = 0x0C;  // then accel y, z and gyro x, y, z, 16 bits each
constexpr uint8_t kRegInternalStatus = 0x21;
constexpr uint8_t kRegAccConf = 0x40;
constexpr uint8_t kRegAccRange = 0x41;
constexpr uint8_t kRegGyrConf = 0x42;
constexpr uint8_t kRegGyrRange = 0x43;
constexpr uint8_t kRegInitCtrl = 0x59;
constexpr uint8_t kRegInitAddr0 = 0x5B;
constexpr uint8_t kRegInitData = 0x5E;
constexpr uint8_t kRegPwrConf = 0x7C;
constexpr uint8_t kRegPwrCtrl = 0x7D;
constexpr uint8_t kRegCmd = 0x7E;

constexpr uint8_t kChipId = 0x24;
constexpr uint8_t kCmdSoftReset = 0xB6;
constexpr uint8_t kInitOk = 0x01;  // INTERNAL_STATUS's message bits
// Filter performance mode, normal averaging, 100Hz.
constexpr uint8_t kAccConf = 0xA8;
constexpr uint8_t kGyrConf = 0xA8;
constexpr uint8_t kAccRange4g = 0x01;
constexpr uint8_t kGyrRange1000 = 0x01;
constexpr uint8_t kPwrCtrlAccGyrTemp = 0x0E;
constexpr uint8_t kPwrConfFifoWakeup = 0x02;  // advanced power save off

constexpr float kAccelPerLsb = 4.0f / 32768.0f;
constexpr float kGyroPerLsb = 1000.0f / 32768.0f;
// The config goes up in pieces this size. Each is a burst write after its address.
constexpr int kChunk = 256;

// Which chip axis is which board axis, and its sign. Not yet checked on a board: the
// bring-up build shows the values, and tilting the right edge down should raise x.
struct Axis {
  uint8_t index;  // 0, 1 or 2: the chip's x, y or z
  float sign;
};
constexpr Axis kBoardAxes[3] = {{0, 1.0f}, {1, 1.0f}, {2, 1.0f}};

i2c_master_dev_handle_t handle(void* dev) { return static_cast<i2c_master_dev_handle_t>(dev); }

esp_err_t writeRegister(void* dev, uint8_t reg, uint8_t value) {
  const uint8_t data[2] = {reg, value};
  return i2c_master_transmit(handle(dev), data, sizeof(data), kI2cTimeoutMs);
}

esp_err_t readRegisters(void* dev, uint8_t reg, uint8_t* out, size_t size) {
  return i2c_master_transmit_receive(handle(dev), &reg, 1, out, size, kI2cTimeoutMs);
}

esp_err_t uploadConfig(void* dev) {
  static_assert(sizeof(bmi270::kConfigFile) % kChunk == 0, "the config splits into chunks");
  uint8_t buffer[1 + kChunk];
  for (int at = 0; at < static_cast<int>(sizeof(bmi270::kConfigFile)); at += kChunk) {
    // The address is in 16-bit words: its low 4 bits in INIT_ADDR_0, the rest in _1.
    const int word = at / 2;
    const uint8_t address[3] = {kRegInitAddr0, static_cast<uint8_t>(word & 0x0F),
                                static_cast<uint8_t>(word >> 4)};
    esp_err_t err = i2c_master_transmit(handle(dev), address, sizeof(address), kI2cTimeoutMs);
    if (err != ESP_OK) return err;
    buffer[0] = kRegInitData;
    std::memcpy(buffer + 1, bmi270::kConfigFile + at, kChunk);
    err = i2c_master_transmit(handle(dev), buffer, sizeof(buffer), kI2cTimeoutMs);
    if (err != ESP_OK) return err;
  }
  return ESP_OK;
}

int16_t le16(const uint8_t* p) { return static_cast<int16_t>(p[0] | (p[1] << 8)); }

}  // namespace

bool Imu::begin() {
  present_ = false;
  for (const uint8_t address : kAddresses) {
    if (i2c_master_probe(i2cBus(), address, kI2cTimeoutMs) != ESP_OK) continue;
    i2c_device_config_t device = {};
    device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    device.device_address = address;
    device.scl_speed_hz = 400000;
    i2c_master_dev_handle_t dev = nullptr;
    if (i2c_master_bus_add_device(i2cBus(), &device, &dev) != ESP_OK) continue;
    uint8_t id = 0;
    if (readRegisters(dev, kRegChipId, &id, 1) == ESP_OK && id == kChipId) {
      dev_ = dev;
      break;
    }
    i2c_master_bus_rm_device(dev);
  }
  if (!dev_) {
    ESP_LOGW(kTag, "no BMI270");
    return false;
  }

  // The soft reset doesn't acknowledge, so its error is expected.
  writeRegister(dev_, kRegCmd, kCmdSoftReset);
  vTaskDelay(pdMS_TO_TICKS(5));
  bool ok = writeRegister(dev_, kRegPwrConf, 0x00) == ESP_OK;
  vTaskDelay(pdMS_TO_TICKS(1));
  ok = ok && writeRegister(dev_, kRegInitCtrl, 0x00) == ESP_OK;
  ok = ok && uploadConfig(dev_) == ESP_OK;
  ok = ok && writeRegister(dev_, kRegInitCtrl, 0x01) == ESP_OK;
  uint8_t status = 0;
  for (int i = 0; ok && i < 20; ++i) {
    vTaskDelay(pdMS_TO_TICKS(10));
    if (readRegisters(dev_, kRegInternalStatus, &status, 1) == ESP_OK && (status & 0x0F) == kInitOk) {
      break;
    }
  }
  if (!ok || (status & 0x0F) != kInitOk) {
    ESP_LOGW(kTag, "BMI270 didn't start (status 0x%02x)", status);
    return false;
  }
  ok = writeRegister(dev_, kRegPwrCtrl, kPwrCtrlAccGyrTemp) == ESP_OK &&
       writeRegister(dev_, kRegAccConf, kAccConf) == ESP_OK &&
       writeRegister(dev_, kRegAccRange, kAccRange4g) == ESP_OK &&
       writeRegister(dev_, kRegGyrConf, kGyrConf) == ESP_OK &&
       writeRegister(dev_, kRegGyrRange, kGyrRange1000) == ESP_OK &&
       writeRegister(dev_, kRegPwrConf, kPwrConfFifoWakeup) == ESP_OK;
  present_ = ok;
  ESP_LOGI(kTag, "BMI270 %s", ok ? "running" : "set-up failed");
  return ok;
}

bool Imu::read(ImuSample& out) {
  if (!present_) return false;
  uint8_t raw[12];
  if (readRegisters(dev_, kRegAccelX, raw, sizeof(raw)) != ESP_OK) return false;
  float accel[3];
  float gyro[3];
  for (int i = 0; i < 3; ++i) {
    accel[i] = le16(raw + i * 2) * kAccelPerLsb;
    gyro[i] = le16(raw + 6 + i * 2) * kGyroPerLsb;
  }
  out.ax = accel[kBoardAxes[0].index] * kBoardAxes[0].sign;
  out.ay = accel[kBoardAxes[1].index] * kBoardAxes[1].sign;
  out.az = accel[kBoardAxes[2].index] * kBoardAxes[2].sign;
  out.gx = gyro[kBoardAxes[0].index] * kBoardAxes[0].sign;
  out.gy = gyro[kBoardAxes[1].index] * kBoardAxes[1].sign;
  out.gz = gyro[kBoardAxes[2].index] * kBoardAxes[2].sign;
  return true;
}

}  // namespace platform
