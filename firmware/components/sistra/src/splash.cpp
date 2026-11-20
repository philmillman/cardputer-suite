#include "sistra/splash.h"

#include <cmath>

#include "ui/theme.h"

namespace sistra {
namespace {

using ui::Canvas;

constexpr float kPi = 3.14159265f;

// Sistra's logo, as on the records: a mint disc with SI / ST / RA stacked in heavy,
// hand-cut letters.
constexpr int kDiscX = 120;
constexpr int kDiscY = 50;
constexpr int kDiscR = 44;

constexpr int kGlyphW = 18;
constexpr int kGlyphH = 18;
constexpr int kLetterGap = 3;
constexpr int kRowGap = 3;

// Drawn by hand to follow the logo's lettering, a pixel per character.
constexpr const char* kS[kGlyphH] = {
    "......#########...",
    "....############..",
    "...####.....#####.",
    "..####.......###..",
    "..####........#...",
    "..######..........",
    "...########.......",
    ".....#########....",
    ".......#########..",
    "...........######.",
    ".............####.",
    "..#...........####",
    ".###..........####",
    ".####........####.",
    "..#####.....#####.",
    "...#############..",
    ".....#########....",
    "..................",
};
constexpr const char* kI[kGlyphH] = {
    "...############...",
    "...############...",
    "......######......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    "......######......",
    "...############...",
    "...############...",
    "..................",
};
constexpr const char* kT[kGlyphH] = {
    "##...........###..",
    "#####......######.",
    "#################.",
    ".###...####...###.",
    "..#....####....#..",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    ".......####.......",
    "......######......",
    ".....########.....",
    ".....########.....",
    "..................",
};
constexpr const char* kR[kGlyphH] = {
    "#############.....",
    "###############...",
    "..####.....#####..",
    "..####......####..",
    "..####......####..",
    "..####.....#####..",
    "..##############..",
    "..############....",
    "..####..#####.....",
    "..####...#####....",
    "..####....#####...",
    "..####.....#####..",
    "..####......#####.",
    "..####.......#####",
    "######........####",
    "######.........###",
    "..................",
    "..................",
};
constexpr const char* kA[kGlyphH] = {
    "........##........",
    ".......####.......",
    "......######......",
    "......######......",
    ".....###..###.....",
    ".....###..####....",
    "....####...###....",
    "....###....####...",
    "...####.....###...",
    "...#############..",
    "..##############..",
    "..###.......####..",
    ".####........###..",
    ".###.........####.",
    "####.........####.",
    "#####.......######",
    "..................",
    "..................",
};

constexpr const char* const* kRows[3][2] = {{kS, kI}, {kS, kT}, {kR, kA}};
constexpr float kRowAt[3] = {380.0f, 560.0f, 740.0f};

constexpr float kDiscMs = 360.0f;
constexpr int kRings = 6;
constexpr float kRingFirstMs = 220.0f;
constexpr float kRingEveryMs = 170.0f;
constexpr float kRingLifeMs = 760.0f;
constexpr float kRingSpeed = 0.13f;  // pixels per ms
constexpr float kNameMs = 1050.0f;

int roundi(float v) { return static_cast<int>(std::floor(v + 0.5f)); }

void disc(Canvas& c, int cx, int cy, int r, uint8_t color) {
  for (int dy = -r; dy <= r; ++dy) {
    const int half = static_cast<int>(std::sqrt(static_cast<float>(r * r - dy * dy)) + 0.5f);
    c.hline(cx - half, cy + dy, 2 * half + 1, color);
  }
}

// The covers' wavy line patterns, as rings rippling out from the disc.
void drawRings(Canvas& c, float t) {
  for (int i = 0; i < kRings; ++i) {
    const float age = t - (kRingFirstMs + kRingEveryMs * static_cast<float>(i));
    if (age < 0.0f || age > kRingLifeMs) continue;
    const float r = static_cast<float>(kDiscR) + 2.0f + age * kRingSpeed;
    const bool late = age > kRingLifeMs * 0.55f;
    const uint8_t color = i % 2 == 0 ? (late ? ui::kSiIndigo : ui::kSiCoral)
                                     : (late ? ui::kSiIndigo : ui::kSiViolet);
    const int dots = static_cast<int>(r * 2.0f * kPi / 1.5f);
    const float phase = age * 0.004f + static_cast<float>(i);
    for (int k = 0; k < dots; ++k) {
      const float a = 2.0f * kPi * static_cast<float>(k) / static_cast<float>(dots);
      const float wave = 2.0f * std::sin(a * 9.0f + phase);
      const float rr = r + wave;
      c.pixel(roundi(static_cast<float>(kDiscX) + std::cos(a) * rr),
              roundi(static_cast<float>(kDiscY) + std::sin(a) * rr), color);
    }
  }
}

void glyph(Canvas& c, int x, int y, const char* const* rows, uint8_t color) {
  for (int gy = 0; gy < kGlyphH; ++gy) {
    for (int gx = 0; gx < kGlyphW; ++gx) {
      if (rows[gy][gx] == '#') c.pixel(x + gx, y + gy, color);
    }
  }
}

void drawLogo(Canvas& c, float t) {
  // The disc swells in, a touch past its size, and settles.
  float r = static_cast<float>(kDiscR);
  if (t < kDiscMs) {
    const float u = t / kDiscMs;
    r *= u * (1.0f + 0.25f * std::sin(u * kPi));
  }
  if (r < 1.0f) return;
  disc(c, kDiscX, kDiscY, roundi(r), t < kDiscMs * 0.5f ? ui::kSiMintDim : ui::kSiMint);

  const int blockW = 2 * kGlyphW + kLetterGap;
  const int blockH = 3 * kGlyphH + 2 * kRowGap;
  const int x0 = kDiscX - blockW / 2;
  const int y0 = kDiscY - blockH / 2 + 2;
  for (int row = 0; row < 3; ++row) {
    if (t < kRowAt[row]) continue;
    // Each row comes in faint, then darkens.
    const uint8_t ink = t - kRowAt[row] < 90.0f ? ui::kSiMintDim : ui::kBlack;
    for (int col = 0; col < 2; ++col) {
      glyph(c, x0 + col * (kGlyphW + kLetterGap), y0 + row * (kGlyphH + kRowGap),
            kRows[row][col], ink);
    }
  }
}

}  // namespace

void SistraSplash::drawArt(Canvas& canvas, float t) {
  drawRings(canvas, t);
  drawLogo(canvas, t);
  if (t >= kNameMs) {
    canvas.text({0, kDiscY + kDiscR + 3, Canvas::kWidth, 9}, "CARDPUTER",
                t - kNameMs < 100.0f ? ui::kSiMintDim : ui::kSiMint, ui::Font::Small,
                ui::Align::Center);
  }
}

int SistraSplash::textTop() const { return kDiscY + kDiscR + 14; }

uint8_t SistraSplash::promptColor(bool bright) const {
  return bright ? ui::kSiMintHi : ui::kSiMint;
}

}  // namespace sistra
