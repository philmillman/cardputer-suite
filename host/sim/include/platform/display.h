// The simulator's screen: the same calls as the board's ST7789 driver, drawing into the
// window's framebuffer. Replaces firmware/components/platform/include/platform/display.h.
#pragma once
#include <cstdint>

// LovyanGFX's colours, as RGB565.
constexpr uint16_t TFT_BLACK = 0x0000;
constexpr uint16_t TFT_WHITE = 0xFFFF;
constexpr uint16_t TFT_BLUE = 0x001F;
constexpr uint16_t TFT_RED = 0xF800;
constexpr uint16_t TFT_GREEN = 0x07E0;

namespace platform {

class Display {
 public:
  static constexpr int kWidth = 240;
  static constexpr int kHeight = 135;

  bool init();
  void fillScreen(uint16_t rgb565);
  void setBrightness(uint8_t level);  // 0-255, as the backlight's PWM
  void setTextColor(uint16_t fg, uint16_t bg);
  void setCursor(int x, int y);
  void print(const char* text);
  // The canvas's palette indices, through `palette`: RGB565, big-endian as the panel takes.
  void pushIndexed(const uint8_t* pixels, const uint16_t* palette);
  void invalidate() {}

 private:
  uint16_t fg_ = TFT_WHITE;
  uint16_t bg_ = TFT_BLACK;
  int cursorX_ = 0;
  int cursorY_ = 0;
};

}  // namespace platform
