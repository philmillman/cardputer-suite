#pragma once
#include <cstdint>

#include "ui/canvas.h"
#include "ui/theme.h"

namespace clack {

// Smooths an edge with the theme's own greys. `cover` is how much of the pixel is inside,
// and `color` is kText, kTextDim or kLine.
inline uint8_t shadeOf(float cover, uint8_t color) {
  if (cover >= 0.8f) return color;
  if (cover < 0.2f) return 0;  // nothing
  if (color == ui::kText) return cover >= 0.45f ? ui::kTextDim : ui::kLine;
  if (color == ui::kTextDim) return ui::kLine;
  return cover >= 0.5f ? color : uint8_t{0};
}

inline void shadePixel(ui::Canvas& canvas, int x, int y, float cover, uint8_t color) {
  const uint8_t shade = shadeOf(cover, color);
  if (shade) canvas.pixel(x, y, shade);
}

}  // namespace clack
