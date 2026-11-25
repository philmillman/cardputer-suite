// The simulator's keyboard: the computer's keys, mapped onto the Cardputer's. Replaces
// firmware/components/platform/include/platform/keyboard.h.
#pragma once
#include <cstdint>

#include "esp_err.h"

namespace platform {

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

class Keyboard {
 public:
  esp_err_t begin();
  bool poll(KeyEvent& event);
};

}  // namespace platform
