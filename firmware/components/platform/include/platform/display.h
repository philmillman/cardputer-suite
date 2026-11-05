#pragma once
#include <M5GFX.h>
#include <lgfx/v1/panel/Panel_ST7789.hpp>

namespace platform {

// 240 x 135 ST7789, configured directly instead of through M5GFX's board
// detection. Detection probes the I2C bus with its own driver, which would clash
// with the ESP-IDF driver the codec and keyboard use.
class Display : public lgfx::LGFX_Device {
 public:
  Display();

 private:
  lgfx::Panel_ST7789 panel_;
  lgfx::Bus_SPI bus_;
  lgfx::Light_PWM light_;
};

}  // namespace platform
