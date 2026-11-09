#pragma once
#include <M5GFX.h>
#include <lgfx/v1/panel/Panel_ST7789.hpp>

namespace platform {

// 240 x 135 ST7789, configured directly instead of through M5GFX's board
// detection. Detection probes the I2C bus with its own driver, which would clash
// with the ESP-IDF driver the codec and keyboard use.
class Display : public lgfx::LGFX_Device {
 public:
  static constexpr int kWidth = 240;
  static constexpr int kHeight = 135;

  Display();

  // Sends a frame of palette indexes, `kWidth` x `kHeight`. `palette` holds RGB565 values
  // already byte-swapped for the panel. Strips of 8 rows that haven't changed since the
  // last push are skipped, and the rest go out by DMA from two alternating buffers.
  void pushIndexed(const uint8_t* pixels, const uint16_t* palette);
  // Sends every strip on the next push, after something drew to the panel directly.
  void invalidate() { pushedOnce_ = false; }

 private:
  static constexpr int kStripRows = 8;
  static constexpr int kStrips = (kHeight + kStripRows - 1) / kStripRows;

  lgfx::Panel_ST7789 panel_;
  lgfx::Bus_SPI bus_;
  lgfx::Light_PWM light_;

  alignas(4) uint16_t strip_[2][kWidth * kStripRows];
  uint32_t stripHash_[kStrips] = {};
  bool pushedOnce_ = false;
};

}  // namespace platform
