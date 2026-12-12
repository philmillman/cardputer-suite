#pragma once
#include <cstdint>

#include "esp_err.h"
#include "platform/keyboard.h"

namespace platform {

// The original Cardputer's keyboard: a matrix the chip scans itself, with no controller
// in between. The pins are in board.h. Gives the same events as Keyboard, so the two
// can be swapped. Only Workshop Cardputer uses it.
class MatrixKeyboard {
 public:
  // Takes over the matrix pins, so the I2C bus on GPIO8 and GPIO9 must be gone first.
  esp_err_t begin();
  // Returns true and fills `event` while there are events to read. Each call with none
  // waiting scans the matrix once, so call it every few ms.
  bool poll(KeyEvent& event);

 private:
  uint64_t scan() const;

  uint64_t reported_ = 0;  // bit row * 14 + col: down as last reported
  uint64_t lastScan_ = 0;
  uint64_t pending_ = 0;  // changed and seen in two scans in a row, not reported yet
  bool fnHeld_ = false;
  bool shiftHeld_ = false;
};

}  // namespace platform
