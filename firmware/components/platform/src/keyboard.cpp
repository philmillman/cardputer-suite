#include "platform/keyboard.h"

#include "driver/gpio.h"
#include "platform/board.h"
#include "platform/i2c_bus.h"

namespace platform {
namespace {

constexpr uint8_t kRegConfig = 0x01;
constexpr uint8_t kRegIntStat = 0x02;
constexpr uint8_t kRegKeyCount = 0x03;
constexpr uint8_t kRegKeyEvent = 0x04;
constexpr uint8_t kRegKpGpio1 = 0x1D;
constexpr uint8_t kRegKpGpio2 = 0x1E;
constexpr uint8_t kRegKpGpio3 = 0x1F;
constexpr uint8_t kConfigKeyEventInterrupt = 0x01;
constexpr uint8_t kIntStatKeyEvent = 0x01;
constexpr int kI2cTimeoutMs = 20;

constexpr char kLayout[4][14] = {
    {'`', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', kKeyDelete},
    {kKeyTab, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\\'},
    {kKeyFn, kKeyShift, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', kKeyEnter},
    {kKeyCtrl, kKeyOpt, kKeyAlt, 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', ' '},
};

}  // namespace

esp_err_t Keyboard::writeRegister(uint8_t reg, uint8_t value) {
  const uint8_t data[2] = {reg, value};
  return i2c_master_transmit(dev_, data, sizeof(data), kI2cTimeoutMs);
}

esp_err_t Keyboard::readRegister(uint8_t reg, uint8_t& value) {
  return i2c_master_transmit_receive(dev_, &reg, 1, &value, 1, kI2cTimeoutMs);
}

esp_err_t Keyboard::begin() {
  i2c_device_config_t device = {};
  device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  device.device_address = board::kTca8418Address;
  device.scl_speed_hz = 400000;
  esp_err_t err = i2c_master_bus_add_device(i2cBus(), &device, &dev_);
  if (err != ESP_OK) return err;

  // 7 rows and 8 columns are in the matrix.
  if ((err = writeRegister(kRegKpGpio1, 0x7F)) != ESP_OK) return err;
  if ((err = writeRegister(kRegKpGpio2, 0xFF)) != ESP_OK) return err;
  if ((err = writeRegister(kRegKpGpio3, 0x00)) != ESP_OK) return err;
  if ((err = writeRegister(kRegConfig, kConfigKeyEventInterrupt)) != ESP_OK) return err;

  // Drop anything left in the FIFO from before a reset.
  uint8_t discard = 0;
  for (int i = 0; i < 10; ++i) readRegister(kRegKeyEvent, discard);
  writeRegister(kRegIntStat, kIntStatKeyEvent);

  gpio_config_t pin = {};
  pin.pin_bit_mask = 1ULL << board::kKeyboardInt;
  pin.mode = GPIO_MODE_INPUT;
  pin.pull_up_en = GPIO_PULLUP_ENABLE;
  return gpio_config(&pin);
}

bool Keyboard::poll(KeyEvent& event) {
  // The interrupt line goes low when events are waiting, which saves an I2C
  // transaction on nearly every poll.
  if (gpio_get_level(board::kKeyboardInt) != 0) return false;

  uint8_t count = 0;
  if (readRegister(kRegKeyCount, count) != ESP_OK) return false;
  if ((count & 0x0F) == 0) {
    writeRegister(kRegIntStat, kIntStatKeyEvent);
    return false;
  }
  uint8_t raw = 0;
  if (readRegister(kRegKeyEvent, raw) != ESP_OK || raw == 0) return false;

  // The raw code is 1 + row * 10 + col in the chip's matrix. The ADV's wiring
  // maps that onto the physical 4 x 14 grid as below (same as M5's firmware).
  const int code = (raw & 0x7F) - 1;
  const int chipRow = code / 10;
  const int chipCol = code % 10;
  const int col = chipRow * 2 + (chipCol > 3 ? 1 : 0);
  const int row = chipCol % 4;
  if (col >= 14) return false;

  event.row = static_cast<uint8_t>(row);
  event.col = static_cast<uint8_t>(col);
  event.key = kLayout[row][col];
  event.pressed = (raw & 0x80) != 0;
  if (event.key == kKeyFn) fnHeld_ = event.pressed;
  if (event.key == kKeyShift) shiftHeld_ = event.pressed;
  event.fnHeld = fnHeld_;
  event.shiftHeld = shiftHeld_;
  return true;
}

}  // namespace platform
