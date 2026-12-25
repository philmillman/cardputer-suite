#include "clack/splash.h"

#include <cmath>

#include "clack/shade.h"
#include "ui/theme.h"

namespace clack {
namespace {

using ui::Canvas;

// The mark is drawn on a square of 24 units, in strokes two units wide.
constexpr float kUnit = 3.4f;
constexpr float kLeft = 120.0f - 12.0f * kUnit;
constexpr float kTop = 3.0f;
constexpr int kNameTop = 86;
constexpr int kWordsTop = 106;

// Timeline, in ms.
constexpr float kPressAt = 300.0f;
constexpr float kPressMs = 50.0f;
constexpr float kHoldMs = 110.0f;
constexpr float kSpringMs = 260.0f;
constexpr float kNameAt = 520.0f;
constexpr float kLetterMs = 45.0f;
constexpr float kWordsAt = 1050.0f;
constexpr float kTravel = 6.0f;  // pixels

// How far a point is from the middle of the nearest stroke, in units.
float distance(float x, float y) {
  // The stem, from the arch's crown to the ring.
  const float dx = x - 12.0f;
  const float stem = y < 2.0f ? std::sqrt(dx * dx + (y - 2.0f) * (y - 2.0f))
                              : (y > 16.0f ? std::sqrt(dx * dx + (y - 16.0f) * (y - 16.0f))
                                           : std::fabs(dx));
  // The ring at its foot.
  const float ry = y - 19.0f;
  const float ring = std::fabs(std::sqrt(dx * dx + ry * ry) - 3.0f);
  // The arms: the top half of a circle, with round ends.
  const float ay = y - 9.0f;
  float arms = 0.0f;
  if (ay <= 0.0f) {
    arms = std::fabs(std::sqrt(dx * dx + ay * ay) - 7.0f);
  } else {
    const float ex = std::fabs(dx) - 7.0f;
    arms = std::sqrt(ex * ex + ay * ay);
  }
  return std::fmin(stem, std::fmin(ring, arms));
}

// How far down the key is: quickly in, and back past level before it settles.
float travel(float t) {
  t -= kPressAt;
  if (t <= 0.0f) return 0.0f;
  if (t < kPressMs) return kTravel * t / kPressMs;
  t -= kPressMs;
  if (t < kHoldMs) return kTravel;
  t -= kHoldMs;
  if (t >= kSpringMs) return 0.0f;
  const float u = t / kSpringMs;
  return kTravel * std::cos(u * 7.85f) * (1.0f - u) * (1.0f - u);
}

// The name in the interface's font, at twice the size, with a p that goes below the line: the
// font keeps every letter above it, and there it reads as a capital.
void drawName(Canvas& canvas, int x, int y, const char* name, int letters, uint8_t color) {
  static constexpr const char* kP[] = {"####.", "#...#", "#...#", "#...#", "####.", "#....", "#...."};
  for (int i = 0; i < letters && name[i]; ++i, x += Canvas::charWidth(ui::Font::Medium)) {
    if (name[i] != 'p') {
      const char one[2] = {name[i], '\0'};
      canvas.text(x, y, one, color, ui::Font::Medium);
      continue;
    }
    for (int gy = 0; gy < 7; ++gy) {
      for (int gx = 0; gx < 5; ++gx) {
        if (kP[gy][gx] == '#') canvas.fillRect(x + gx * 2, y + 4 + gy * 2, 2, 2, color);
      }
    }
  }
}

void drawAnchor(Canvas& canvas, float down, uint8_t color) {
  const int x0 = static_cast<int>(kLeft);
  const int size = static_cast<int>(24.0f * kUnit) + 1;
  const int y0 = static_cast<int>(std::floor(kTop + down));
  for (int py = y0; py < y0 + size + 1; ++py) {
    for (int px = x0; px < x0 + size; ++px) {
      const float x = (static_cast<float>(px) + 0.5f - kLeft) / kUnit;
      const float y = (static_cast<float>(py) + 0.5f - kTop - down) / kUnit;
      const float cover = 0.5f + (1.0f - distance(x, y)) * kUnit;
      shadePixel(canvas, px, py, cover, color);
    }
  }
}

}  // namespace

void ClackSplash::drawArt(Canvas& canvas, float t) {
  const float down = travel(t);
  const bool pressed = t >= kPressAt && t < kPressAt + kPressMs + kHoldMs;
  drawAnchor(canvas, down, t < 90.0f ? ui::kLine : (pressed || t < 180.0f ? ui::kTextDim : ui::kText));

  static constexpr char kName[] = "clackputer";
  const int typed = t < kNameAt ? 0 : static_cast<int>((t - kNameAt) / kLetterMs) + 1;
  const int x = (Canvas::kWidth - Canvas::textWidth(kName, ui::Font::Medium)) / 2;
  drawName(canvas, x, kNameTop, kName, typed, ui::kText);
  if (t >= kWordsAt) {
    canvas.text({0, kWordsTop, Canvas::kWidth, 10}, "nautical artifacts", ui::kTextDim,
                ui::Font::Small, ui::Align::Center);
  }
}

// The status would go where the words are, so the firmware doesn't set one.
int ClackSplash::textTop() const { return kWordsTop + 2; }

uint8_t ClackSplash::promptColor(bool bright) const { return bright ? ui::kText : ui::kTextDim; }

}  // namespace clack
