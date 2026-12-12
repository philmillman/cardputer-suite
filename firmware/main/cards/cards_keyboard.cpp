#include "cards_keyboard.h"

#include "esp_log.h"
#include "platform/board.h"
#include "platform/i2c_bus.h"

namespace wscards {
namespace {

constexpr const char* kTag = "keyboard";
constexpr int kProbeTimeoutMs = 20;
constexpr int kProbeTries = 3;

// The ADV has its keyboard controller and codec on I2C; the original has no I2C bus,
// and nothing on GPIO8 and GPIO9 answers. Either chip answering means an ADV.
bool isAdv() {
  const uint8_t addresses[] = {board::kTca8418Address, board::kEs8311Address};
  for (int i = 0; i < kProbeTries; ++i) {
    for (uint8_t address : addresses) {
      if (i2c_master_probe(platform::i2cBus(), address, kProbeTimeoutMs) == ESP_OK) return true;
    }
  }
  return false;
}

}  // namespace

esp_err_t Keyboard::begin() {
  if (isAdv()) {
    const esp_err_t err = adv_.begin();
    ok_ = err == ESP_OK;
    return err;
  }
  ESP_LOGI(kTag, "no I2C keyboard, scanning the original Cardputer's matrix");
  esp_err_t err = platform::i2cBusRelease();
  if (err != ESP_OK) return err;
  useMatrix_ = true;
  err = matrix_.begin();
  ok_ = err == ESP_OK;
  return err;
}

bool Keyboard::poll(platform::KeyEvent& event) {
  if (useMatrix_) return ok_ && matrix_.poll(event);
  return adv_.poll(event);
}

}  // namespace wscards
