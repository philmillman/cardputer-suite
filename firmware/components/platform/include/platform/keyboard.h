#pragma once
#include <cstdint>

#include "driver/i2c_master.h"
#include "esp_err.h"

namespace platform {

// Values for KeyEvent::key that aren't printable.
enum Key : char {
  kKeyFn = 1,
  kKeyShift = 2,
  kKeyCtrl = 3,
  kKeyOpt = 4,
  kKeyAlt = 5,
  kKeyTab = '\t',
  kKeyEnter = '\n',
  kKeyDelete = '\b',
};

struct KeyEvent {
  uint8_t row = 0;  // 0-3, top to bottom
  uint8_t col = 0;  // 0-13, left to right
  char key = 0;     // unshifted character or a Key value
  bool pressed = false;
  bool fnHeld = false;
  bool shiftHeld = false;
};

// TCA8418 keypad controller. Its FIFO holds 10 events, so polling every few ms
// doesn't lose any.
class Keyboard {
 public:
  esp_err_t begin();
  // Returns true and fills `event` while there are events to read.
  bool poll(KeyEvent& event);

 private:
  esp_err_t writeRegister(uint8_t reg, uint8_t value);
  esp_err_t readRegister(uint8_t reg, uint8_t& value);

  i2c_master_dev_handle_t dev_ = nullptr;
  bool fnHeld_ = false;
  bool shiftHeld_ = false;
};

}  // namespace platform
