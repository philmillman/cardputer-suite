// The startup screen. The text under the art is the same for every firmware; Bay Mud's art
// is here too: the red skull's lid cracks open, the Bay Mud logo rises out of it and lands
// beside it, and the lid drops shut.
#include <algorithm>
#include <cmath>

#include "splash_art.h"
#include "ui/app.h"
#include "ui/screens.h"
#include "ui/theme.h"

namespace ui {
namespace {

using namespace splash_art;

// The skull's pixel codes, from host/tools/make_splash_art.py, as palette colours.
constexpr uint8_t kSkullColors[16] = {kBlack,     kSkullRed,  kSkullLight, kSkullGloss,
                                      kSkullShade, kSkullEdge, kSkullInside, kMint,
                                      kMintLight, kBlack,     kBlack,      kBlack,
                                      kBlack,     kBlack,     kBlack,      kBlack};

// Both rest on the same line: the logo on the left, and the skull on the right, facing it.
constexpr int kGround = 106;
constexpr int kLogoX = 18;
constexpr int kLogoY = kGround - kLogoHeight;
constexpr int kSkullX = 150;
constexpr int kSkullY = kGround - kSkullHeight;

// Timeline, in ms.
constexpr float kOpenStart = 200.0f;
constexpr float kOpenEnd = 550.0f;
constexpr float kFlightStart = 450.0f;
constexpr float kFlightEnd = 1100.0f;
constexpr float kBounceEnd = 1350.0f;
constexpr float kCloseStart = 1050.0f;
constexpr float kCloseEnd = 1250.0f;

float clamp01(float v) { return std::min(1.0f, std::max(0.0f, v)); }
float progress(float t, float from, float to) { return clamp01((t - from) / (to - from)); }
float easeOut(float p) { return 1.0f - (1.0f - p) * (1.0f - p) * (1.0f - p); }
float easeInOut(float p) { return p < 0.5f ? 4.0f * p * p * p : 1.0f - std::pow(-2.0f * p + 2.0f, 3.0f) / 2.0f; }

uint8_t skullCode(int x, int y) {
  const uint8_t pair = kSkull[y][x / 2];
  return (x % 2 == 0) ? static_cast<uint8_t>(pair >> 4) : static_cast<uint8_t>(pair & 0x0F);
}

bool logoPixel(int x, int y) { return (kLogo[y][x / 8] >> (7 - x % 8)) & 1; }

// How open the lid is, 0 to 1.
float lidOpen(float t) {
  if (t < kCloseStart) return easeOut(progress(t, kOpenStart, kOpenEnd));
  // It drops faster than it opened, as a lid would.
  const float p = progress(t, kCloseStart, kCloseEnd);
  return 1.0f - p * p;
}

void drawHead(Canvas& canvas) {
  for (int x = 0; x < kSkullWidth; ++x) {
    for (int y = kSkullCrack[x]; y < kSkullHeight; ++y) {
      const uint8_t code = skullCode(x, y);
      if (code) canvas.pixel(kSkullX + x, kSkullY + y, kSkullColors[code]);
    }
  }
}

// The lid is hinged at the back of the head, so the front, on the left, swings up. Each
// column lifts by more the nearer the front it is, which reads as a tilt without rotating
// anything.
void drawLid(Canvas& canvas, float open) {
  for (int x = 0; x < kSkullWidth; ++x) {
    const float front = 1.0f - static_cast<float>(x) / kSkullWidth;
    const float lift = open * (3.0f + 24.0f * front);
    const int dy = -static_cast<int>(lift + 0.5f);
    const int dx = static_cast<int>(open * 3.0f + 0.5f);
    for (int y = 0; y < kSkullCrack[x]; ++y) {
      const uint8_t code = skullCode(x, y);
      if (code) canvas.pixel(kSkullX + x + dx, kSkullY + y + dy, kSkullColors[code]);
    }
  }
}

// The dark inside, seen through the opening.
void drawOpening(Canvas& canvas, float open) {
  if (open <= 0.02f) return;
  // Over the cranium, where the crack runs: a little back from the face, and dipping toward
  // the front.
  const float cx = kSkullX + 32.0f;
  const float cy = kSkullY + 21.5f;
  const float rx = 25.0f;
  const float ry = 2.0f + 4.0f * open;
  for (int y = static_cast<int>(cy - ry); y <= static_cast<int>(cy + ry); ++y) {
    for (int x = static_cast<int>(cx - rx); x <= static_cast<int>(cx + rx); ++x) {
      const float nx = (static_cast<float>(x) - cx) / rx;
      const float ny = (static_cast<float>(y) - cy) / ry;
      const float d = nx * nx + ny * ny;
      if (d <= 1.0f) canvas.pixel(x, y, d > 0.7f ? kSkullShade : kSkullInside);
    }
  }
}

// The logo at `scale`, centred on (cx, cy).
void drawLogo(Canvas& canvas, float cx, float cy, float scale) {
  const int w = std::max(1, static_cast<int>(kLogoWidth * scale + 0.5f));
  const int h = std::max(1, static_cast<int>(kLogoHeight * scale + 0.5f));
  const int left = static_cast<int>(cx - w / 2.0f + 0.5f);
  const int top = static_cast<int>(cy - h / 2.0f + 0.5f);
  for (int y = 0; y < h; ++y) {
    const int sy = std::min(kLogoHeight - 1, y * kLogoHeight / h);
    for (int x = 0; x < w; ++x) {
      const int sx = std::min(kLogoWidth - 1, x * kLogoWidth / w);
      if (logoPixel(sx, sy)) canvas.pixel(left + x, top + y, kMint);
    }
  }
}

}  // namespace

void BayMudSplash::drawArt(Canvas& canvas, float t) {
  const float open = lidOpen(t);

  // The logo flies from inside the skull, arcing up and over to its place on the left.
  const float flight = easeInOut(progress(t, kFlightStart, kFlightEnd));
  const float startX = kSkullX + 32.0f;
  const float startY = kSkullY + 22.0f;
  const float endX = kLogoX + kLogoWidth / 2.0f;
  const float endY = kLogoY + kLogoHeight / 2.0f;
  // Up out of the skull first, then over to the left.
  const float peakX = startX - 15.0f;
  const float peakY = -15.0f;
  const float u = 1.0f - flight;
  float logoX = u * u * startX + 2.0f * u * flight * peakX + flight * flight * endX;
  float logoY = u * u * startY + 2.0f * u * flight * peakY + flight * flight * endY;
  // It stays small until it's clear of the skull, then grows into place.
  const float scale = 0.08f + 0.92f * std::pow(flight, 1.8f);
  // A small hop as it lands.
  if (t > kFlightEnd && t < kBounceEnd) {
    const float q = progress(t, kFlightEnd, kBounceEnd);
    logoY -= 5.0f * std::fabs(std::sin(q * 6.2832f)) * (1.0f - q);
  }
  if (t >= kBounceEnd) {
    logoX = endX;
    logoY = endY;
  }

  // Back to front: the opening, the logo, the head that hides its lower part while it's
  // still inside, and the lid.
  drawOpening(canvas, open);
  if (t >= kFlightStart) drawLogo(canvas, logoX, logoY, scale);
  drawHead(canvas);
  drawLid(canvas, open);
}

int BayMudSplash::textTop() const { return kGround + 6; }

void SplashScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  canvas.fillRect(body, kBlack);
  // Signed, since the screen is up before the animation starts.
  const int32_t elapsed = static_cast<int32_t>(app.now() - startMs_);
  if (elapsed < 0) {
    drawMessages(canvas, body);
    return;
  }
  drawArt(canvas, static_cast<float>(elapsed));

  // Start-up text underneath: errors if there are any, otherwise the status and hint.
  // Once it's waiting, a prompt that pulses slowly, above any errors.
  const bool pulse = waitForKey_ && (app.now() / 600) % 2 == 0;
  const uint8_t promptColor = pulse ? kMintLight : kMint;
  if (count_ > 0) {
    const int top = drawMessages(canvas, body);
    if (waitForKey_) {
      canvas.fillRect(body.x, top - 13, body.w, 11, kBlack);
      canvas.text({body.x, top - 12, body.w, 10}, "Press any key", promptColor, Font::Small,
                  Align::Center);
    }
    return;
  }
  const int top = textTop();
  canvas.text({body.x, top, body.w, 10}, status_, kTextDim, Font::Small, Align::Center);
  if (waitForKey_) {
    canvas.text({body.x, top + 11, body.w, 10}, "Press any key", promptColor, Font::Small,
                Align::Center);
    return;
  }
  canvas.text({body.x, top + 11, body.w, 10}, hint_, kLine, Font::Small, Align::Center);
}

int SplashScreen::drawMessages(Canvas& canvas, const Rect& body) {
  const int top = body.bottom() - count_ * 10 - 2;
  if (count_ == 0) return top;
  canvas.fillRect(body.x, top - 2, body.w, body.bottom() - top + 2, kBlack);
  for (int i = 0; i < count_; ++i) {
    canvas.text({body.x + kMargin, top + i * 10, body.w - 2 * kMargin, 10}, messages_[i],
                colors_[i], Font::Small, Align::Center);
  }
  return top;
}

}  // namespace ui
