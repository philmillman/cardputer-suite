#pragma once
#include "esp_err.h"
#include "platform/keyboard.h"
#include "platform/matrix_keyboard.h"

namespace wscards {

// Workshop Cardputer runs on both Cardputers, so it finds out which keyboard it has: the
// ADV's TCA8418 on I2C, or the original's matrix. Bay Mud and Sistra only use the ADV's.
class Keyboard {
 public:
  esp_err_t begin();
  bool poll(platform::KeyEvent& event);
  // False until begin() has a keyboard that works, so start-up doesn't wait for a key.
  bool ok() const { return ok_; }

 private:
  platform::Keyboard adv_;
  platform::MatrixKeyboard matrix_;
  bool useMatrix_ = false;
  bool ok_ = false;
};

}  // namespace wscards
