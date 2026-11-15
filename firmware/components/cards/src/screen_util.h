#pragma once
// Drawing helpers the card screens share. Not part of the component's interface.
#include <algorithm>
#include <cstdio>

#include "ui/canvas.h"
#include "ui/theme.h"

namespace cards {
namespace detail {

constexpr int kLineStep = 10;  // a line of small text and the gap under it
constexpr int kParagraphGap = 4;

inline void copyText(char* out, size_t size, const char* text) {
  std::snprintf(out, size, "%s", text ? text : "");
}

inline int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

// The large size when it fits the width, else the small one. Returns the y under it.
inline int headline(ui::Canvas& canvas, int y, const char* text, uint8_t color) {
  const int width = ui::Canvas::kWidth - 2 * ui::kMargin;
  const bool big = ui::Canvas::textWidth(text, ui::Font::Medium) <= width;
  const ui::Font font = big ? ui::Font::Medium : ui::Font::Small;
  canvas.text(ui::kMargin, y, text, color, font, width);
  return y + ui::Canvas::lineHeight(font) + (big ? 6 : 8);
}

// One line, cut to the width.
inline void line(ui::Canvas& canvas, int x, int y, const char* text, uint8_t color) {
  canvas.text(x, y, text, color, ui::Font::Small, ui::Canvas::kWidth - ui::kMargin - x);
}

// Centred in the body, in the large size when it fits and the small one when not.
inline void centered(ui::Canvas& canvas, const ui::Rect& body, int y, const char* text,
                     uint8_t color) {
  const bool big = ui::Canvas::textWidth(text, ui::Font::Medium) <= body.w - 2 * ui::kMargin;
  const ui::Font font = big ? ui::Font::Medium : ui::Font::Small;
  canvas.text({body.x, y, body.w, ui::Canvas::lineHeight(font)}, text, color, font,
              ui::Align::Center);
}

// A scroll mark down the right edge of `area`, `visible` rows of `rowHeight` of `count`.
inline void scrollMark(ui::Canvas& canvas, const ui::Rect& area, int visible, int rowHeight, int count,
                int scroll) {
  const int trackH = visible * rowHeight - 2;
  const int thumbH = std::max(6, trackH * visible / std::max(1, count));
  const int thumbY = area.y + (trackH - thumbH) * scroll / std::max(1, count - visible);
  canvas.vline(area.right() - 1, area.y, trackH, ui::kPanelHi);
  canvas.fillRect(area.right() - 2, thumbY, 2, thumbH, ui::kTextDim);
}

}  // namespace detail
}  // namespace cards
