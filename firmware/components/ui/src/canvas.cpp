#include "ui/canvas.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "font5x7.h"

namespace ui {
namespace {

int scaleOf(Font font) {
  switch (font) {
    case Font::Medium: return 2;
    case Font::Large: return 3;
    default: return 1;
  }
}

}  // namespace

void Canvas::clear(uint8_t color) { std::memset(pixels_, color, sizeof(pixels_)); }

void Canvas::pixel(int x, int y, uint8_t color) {
  if (x < clip_.x || y < clip_.y || x >= clip_.right() || y >= clip_.bottom()) return;
  pixels_[y * kWidth + x] = color;
}

void Canvas::fillRect(int x, int y, int w, int h, uint8_t color) {
  const int x0 = std::max(x, clip_.x);
  const int y0 = std::max(y, clip_.y);
  const int x1 = std::min(x + w, clip_.right());
  const int y1 = std::min(y + h, clip_.bottom());
  if (x0 >= x1 || y0 >= y1) return;
  for (int row = y0; row < y1; ++row) {
    std::memset(&pixels_[row * kWidth + x0], color, static_cast<size_t>(x1 - x0));
  }
}

void Canvas::rect(int x, int y, int w, int h, uint8_t color) {
  if (w <= 0 || h <= 0) return;
  hline(x, y, w, color);
  hline(x, y + h - 1, w, color);
  vline(x, y, h, color);
  vline(x + w - 1, y, h, color);
}

void Canvas::line(int x0, int y0, int x1, int y1, uint8_t color) {
  const int dx = std::abs(x1 - x0);
  const int dy = -std::abs(y1 - y0);
  const int sx = x0 < x1 ? 1 : -1;
  const int sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    pixel(x0, y0, color);
    if (x0 == x1 && y0 == y1) return;
    const int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

void Canvas::glyph(int x, int y, char c, uint8_t color, int scale) {
  if (c < 0x20 || c > 0x7E) c = '?';
  const uint8_t* columns = kFont5x7[c - 0x20];
  for (int col = 0; col < 5; ++col) {
    const uint8_t bits = columns[col];
    for (int row = 0; row < 7; ++row) {
      if (bits & (1u << row)) fillRect(x + col * scale, y + row * scale, scale, scale, color);
    }
  }
}

int Canvas::text(int x, int y, const char* s, uint8_t color, Font font, int maxWidth) {
  const int scale = scaleOf(font);
  const int advance = 6 * scale;
  int width = 0;
  for (; *s; ++s) {
    // The last column of a cell is spacing, so a glyph fits if its 5 columns do.
    if (maxWidth >= 0 && width + 5 * scale > maxWidth) break;
    glyph(x + width, y, *s, color, scale);
    width += advance;
  }
  return width;
}

int Canvas::text(const Rect& r, const char* s, uint8_t color, Font font, Align align) {
  const int w = std::min(textWidth(s, font), r.w);
  int x = r.x;
  if (align == Align::Center) x = r.x + (r.w - w) / 2;
  if (align == Align::Right) x = r.right() - w;
  const int y = r.y + (r.h - 7 * scaleOf(font)) / 2;
  return text(x, y, s, color, font, r.w);
}

int Canvas::charWidth(Font font) { return 6 * scaleOf(font); }
int Canvas::lineHeight(Font font) { return 8 * scaleOf(font); }

int Canvas::textWidth(const char* s, Font font) {
  const int n = static_cast<int>(std::strlen(s));
  // Leave off the spacing column after the last character.
  return n == 0 ? 0 : n * charWidth(font) - scaleOf(font);
}

void Canvas::setClip(const Rect& r) {
  const int x0 = std::max(r.x, 0);
  const int y0 = std::max(r.y, 0);
  const int x1 = std::min(r.right(), kWidth);
  const int y1 = std::min(r.bottom(), kHeight);
  clip_ = {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

}  // namespace ui
