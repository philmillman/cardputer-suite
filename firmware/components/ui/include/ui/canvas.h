#pragma once
#include <cstdint>

namespace ui {

struct Rect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  int right() const { return x + w; }
  int bottom() const { return y + h; }
  Rect inset(int d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
};

// The 5x7 font scaled up. Cells are 6x8, 12x16 and 18x24 pixels.
enum class Font : uint8_t { Small, Medium, Large };
enum class Align : uint8_t { Left, Center, Right };

// The whole screen, one palette index per pixel: 32KB. The device and the desktop renderer
// both draw into this, so they show the same pixels.
class Canvas {
 public:
  static constexpr int kWidth = 240;
  static constexpr int kHeight = 135;

  void clear(uint8_t color);
  void pixel(int x, int y, uint8_t color);
  void fillRect(int x, int y, int w, int h, uint8_t color);
  void fillRect(const Rect& r, uint8_t color) { fillRect(r.x, r.y, r.w, r.h, color); }
  void rect(int x, int y, int w, int h, uint8_t color);
  void rect(const Rect& r, uint8_t color) { rect(r.x, r.y, r.w, r.h, color); }
  void hline(int x, int y, int w, uint8_t color) { fillRect(x, y, w, 1, color); }
  void vline(int x, int y, int h, uint8_t color) { fillRect(x, y, 1, h, color); }
  void line(int x0, int y0, int x1, int y1, uint8_t color);

  // Stops at the first character that doesn't fit in `maxWidth`, if given. Returns the
  // width drawn.
  int text(int x, int y, const char* s, uint8_t color, Font font = Font::Small,
           int maxWidth = -1);
  // Centred vertically in `r`.
  int text(const Rect& r, const char* s, uint8_t color, Font font, Align align);

  static int charWidth(Font font);
  static int lineHeight(Font font);
  static int textWidth(const char* s, Font font);

  // Drawing outside the clip rectangle is dropped.
  void setClip(const Rect& r);
  void clearClip() { clip_ = {0, 0, kWidth, kHeight}; }

  const uint8_t* pixels() const { return pixels_; }
  uint8_t at(int x, int y) const { return pixels_[y * kWidth + x]; }

 private:
  void glyph(int x, int y, char c, uint8_t color, int scale);

  uint8_t pixels_[kWidth * kHeight] = {};
  Rect clip_{0, 0, kWidth, kHeight};
};

}  // namespace ui
