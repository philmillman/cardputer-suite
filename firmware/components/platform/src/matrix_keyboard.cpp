#include "platform/matrix_keyboard.h"

#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "key_layout.h"
#include "platform/board.h"

namespace platform {
namespace {

constexpr int kLines = 8;
constexpr int kInputs = 7;
constexpr int kColumns = 14;
// Time for a released key's input to be pulled back up after the line changes.
constexpr uint32_t kSettleUs = 3;

void selectLine(int line) {
  for (int i = 0; i < 3; ++i) gpio_set_level(board::kMatrixSelect[i], (line >> i) & 1);
}

}  // namespace

esp_err_t MatrixKeyboard::begin() {
  uint64_t selectMask = 0;
  for (gpio_num_t pin : board::kMatrixSelect) {
    gpio_reset_pin(pin);
    selectMask |= 1ULL << pin;
  }
  uint64_t inputMask = 0;
  for (gpio_num_t pin : board::kMatrixInputs) {
    gpio_reset_pin(pin);
    inputMask |= 1ULL << pin;
  }

  gpio_config_t select = {};
  select.pin_bit_mask = selectMask;
  select.mode = GPIO_MODE_OUTPUT;
  esp_err_t err = gpio_config(&select);
  if (err != ESP_OK) return err;
  gpio_config_t inputs = {};
  inputs.pin_bit_mask = inputMask;
  inputs.mode = GPIO_MODE_INPUT;
  inputs.pull_up_en = GPIO_PULLUP_ENABLE;
  if ((err = gpio_config(&inputs)) != ESP_OK) return err;
  selectLine(0);

  // Keys held at start-up are reported as pressed, as the TCA8418 does.
  lastScan_ = scan();
  return ESP_OK;
}

uint64_t MatrixKeyboard::scan() const {
  // Line i and input j are the key at row 3 - i % 4, column 2j, or 2j + 1 for the first
  // four lines. The same mapping as M5Stack's IOMatrix.cpp.
  uint64_t down = 0;
  for (int line = 0; line < kLines; ++line) {
    selectLine(line);
    esp_rom_delay_us(kSettleUs);
    const int row = 3 - (line & 3);
    for (int j = 0; j < kInputs; ++j) {
      if (gpio_get_level(board::kMatrixInputs[j]) != 0) continue;
      const int col = 2 * j + (line > 3 ? 0 : 1);
      down |= 1ULL << (row * kColumns + col);
    }
  }
  selectLine(0);
  return down;
}

bool MatrixKeyboard::poll(KeyEvent& event) {
  if (pending_ == 0) {
    // A change counts once two scans in a row agree on it, which rides out bounce.
    const uint64_t now = scan();
    pending_ = (now ^ reported_) & ~(now ^ lastScan_);
    lastScan_ = now;
    if (pending_ == 0) return false;
  }
  const int bit = __builtin_ctzll(pending_);
  const uint64_t mask = 1ULL << bit;
  pending_ &= ~mask;
  reported_ ^= mask;

  event.row = static_cast<uint8_t>(bit / kColumns);
  event.col = static_cast<uint8_t>(bit % kColumns);
  event.key = kKeyLayout[event.row][event.col];
  event.pressed = (reported_ & mask) != 0;
  if (event.key == kKeyFn) fnHeld_ = event.pressed;
  if (event.key == kKeyShift) shiftHeld_ = event.pressed;
  event.fnHeld = fnHeld_;
  event.shiftHeld = shiftHeld_;
  return true;
}

}  // namespace platform
