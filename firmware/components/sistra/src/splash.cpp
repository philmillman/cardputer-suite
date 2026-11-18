#include "sistra/splash.h"

#include <cmath>

#include "ui/theme.h"

namespace sistra {
namespace {

using ui::Canvas;

constexpr float kPi = 3.14159265f;

// The instrument, drawn upright and then turned about the foot of its handle.
constexpr float kPivotX = 50.0f;
constexpr float kPivotY = 124.0f;
constexpr float kFrameX = 50.0f;   // centre of the loop
constexpr float kFrameY = 54.0f;
constexpr float kFrameRx = 19.0f;
constexpr float kFrameRy = 40.0f;
constexpr float kNeckY = 94.0f;    // where the loop's two ends meet the handle
constexpr int kRods = 3;
constexpr float kRodY[kRods] = {36.0f, 52.0f, 68.0f};

constexpr int kRings = 4;
constexpr float kRingAt[kRings] = {220.0f, 400.0f, 580.0f, 760.0f};
constexpr float kRingLifeMs = 720.0f;
constexpr float kRingSpeed = 0.13f;  // pixels per ms

constexpr const char* kName = "SISTRA";
constexpr int kNameX = 108;
constexpr int kNameY = 38;
constexpr float kNameStartMs = 560.0f;
constexpr float kLetterMs = 85.0f;
constexpr float kSubtitleMs = 1150.0f;

struct Turn {
  float cosA;
  float sinA;
  float x(float px, float py) const {
    return kPivotX + (px - kPivotX) * cosA - (py - kPivotY) * sinA;
  }
  float y(float px, float py) const {
    return kPivotY + (px - kPivotX) * sinA + (py - kPivotY) * cosA;
  }
};

int round(float v) { return static_cast<int>(std::floor(v + 0.5f)); }

// A bar two pixels wide, lit on one side.
void bar(Canvas& c, const Turn& turn, float x0, float y0, float x1, float y1, uint8_t color,
         uint8_t light) {
  const int ax = round(turn.x(x0, y0));
  const int ay = round(turn.y(x0, y0));
  const int bx = round(turn.x(x1, y1));
  const int by = round(turn.y(x1, y1));
  c.line(ax + 1, ay, bx + 1, by, color);
  c.line(ax, ay + 1, bx, by + 1, color);
  c.line(ax, ay, bx, by, light);
}

// Half the loop's inside width at height `y`, or 0 outside it.
float frameHalfWidth(float y) {
  const float dy = (y - kFrameY) / kFrameRy;
  if (dy <= -1.0f || dy >= 1.0f) return 0.0f;
  return kFrameRx * std::sqrt(1.0f - dy * dy);
}

// How far the instrument leans at `t`: a few quick shakes that die away.
float lean(float t) {
  if (t < 150.0f || t > 1150.0f) return 0.0f;
  const float s = t - 150.0f;
  return 0.20f * std::sin(2.0f * kPi * s / 180.0f) * std::exp(-s / 520.0f);
}

void drawRings(Canvas& c, float t) {
  const float cx = kFrameX;
  const float cy = kFrameY;
  for (int i = 0; i < kRings; ++i) {
    const float age = t - kRingAt[i];
    if (age < 0.0f || age > kRingLifeMs) continue;
    const float r = kFrameRx + 6.0f + age * kRingSpeed * 1.0f;
    const uint8_t color = age < kRingLifeMs * 0.45f ? ui::kSiRing : ui::kSiRingDim;
    // Arcs to either side, leaving the instrument and the name clear.
    const int dots = static_cast<int>(r * 1.6f);
    for (int k = 0; k <= dots; ++k) {
      const float a = -1.05f + 2.1f * static_cast<float>(k) / static_cast<float>(dots);
      const float ex = std::cos(a) * r * 0.62f;
      const float ey = std::sin(a) * r;
      const int xr = round(cx + ex);
      const int xl = round(cx - ex);
      const int y = round(cy + ey);
      if (xr < kNameX - 6) c.pixel(xr, y, color);
      c.pixel(xl, y, color);
    }
  }
}

void drawInstrument(Canvas& c, float t) {
  const float a = lean(t);
  const Turn turn{std::cos(a), std::sin(a)};
  // It fades up from the dark first.
  const bool dim = t < 120.0f;
  const uint8_t metal = dim ? ui::kSiBronzeDim : ui::kSiBronze;
  const uint8_t light = dim ? ui::kSiBronzeDim : ui::kSiBronzeHi;

  // Handle, with a knob at the foot and a collar at the neck.
  bar(c, turn, kPivotX, kPivotY - 2.0f, kPivotX, kNeckY, metal, light);
  bar(c, turn, kPivotX - 3.0f, kPivotY - 2.0f, kPivotX + 3.0f, kPivotY - 2.0f, metal, light);
  bar(c, turn, kPivotX - 4.0f, kNeckY + 2.0f, kPivotX + 4.0f, kNeckY + 2.0f, metal, light);

  // The loop: the top of an ellipse, its ends drawn in to the neck.
  constexpr int kSegments = 28;
  constexpr float kFrom = -0.45f;
  constexpr float kTo = kPi + 0.45f;
  float px = 0.0f;
  float py = 0.0f;
  for (int i = 0; i <= kSegments; ++i) {
    const float th = kFrom + (kTo - kFrom) * static_cast<float>(i) / kSegments;
    const float x = kFrameX + kFrameRx * std::cos(th);
    const float y = kFrameY - kFrameRy * std::sin(th);
    if (i > 0) bar(c, turn, px, py, x, y, metal, light);
    px = x;
    py = y;
  }
  const float endY = kFrameY + kFrameRy * std::sin(0.45f);
  const float endX = kFrameRx * std::cos(0.45f);
  bar(c, turn, kFrameX + endX, endY, kPivotX, kNeckY, metal, light);
  bar(c, turn, kFrameX - endX, endY, kPivotX, kNeckY, metal, light);

  // Rods through the loop, each with two jingles that slide behind the shake.
  const float slide = t < 120.0f ? 0.0f : -lean(t - 70.0f) * 22.0f;
  for (int r = 0; r < kRods; ++r) {
    const float y = kRodY[r];
    const float half = frameHalfWidth(y) + 5.0f;
    bar(c, turn, kFrameX - half, y, kFrameX + half, y, ui::kSiBronzeDim, metal);
    // Hooked ends.
    bar(c, turn, kFrameX - half, y - 2.0f, kFrameX - half, y + 1.0f, metal, light);
    bar(c, turn, kFrameX + half, y - 2.0f, kFrameX + half, y + 1.0f, metal, light);
    for (int j = 0; j < 2; ++j) {
      const float home = (j == 0 ? -0.45f : 0.45f) * (half - 5.0f);
      const float jx = kFrameX + home + slide * (r == 1 ? -0.8f : 1.0f);
      const int x = round(turn.x(jx, y));
      const int yy = round(turn.y(jx, y));
      c.fillRect(x - 2, yy - 3, 4, 7, metal);
      c.vline(x - 2, yy - 3, 7, light);
    }
  }
}

void drawName(Canvas& c, float t) {
  if (t < kNameStartMs) return;
  const int shown = static_cast<int>((t - kNameStartMs) / kLetterMs) + 1;
  const int cell = Canvas::charWidth(ui::Font::Large);
  char letter[2] = {0, 0};
  for (int i = 0; kName[i] && i < shown; ++i) {
    letter[0] = kName[i];
    // The newest letter comes in dim for a moment.
    const bool fresh = i == shown - 1 && t - kNameStartMs - i * kLetterMs < kLetterMs * 0.6f;
    c.text(kNameX + i * cell, kNameY, letter, fresh ? ui::kSiBronze : ui::kSiBronzeHi,
           ui::Font::Large);
  }
  if (t >= kSubtitleMs) {
    const int width = 6 * cell;
    c.text({kNameX, kNameY + 30, width, 12}, "CARDPUTER", ui::kTextDim, ui::Font::Small,
           ui::Align::Center);
    c.hline(kNameX, kNameY + 27, width, ui::kSiRingDim);
  }
}

}  // namespace

void SistraSplash::drawArt(Canvas& canvas, float t) {
  drawRings(canvas, t);
  drawInstrument(canvas, t);
  drawName(canvas, t);
}

int SistraSplash::textTop() const { return 104; }

uint8_t SistraSplash::promptColor(bool bright) const {
  return bright ? ui::kSiBronzeHi : ui::kSiBronze;
}

}  // namespace sistra
