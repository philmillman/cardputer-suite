// Workshop Cardputer's start-up screen: a program card drops into the slot of a Workshop
// Computer, and its LEDs light up.
#include "cards/splash.h"

#include <algorithm>
#include <cmath>

#include "ui/theme.h"
#include "workshop_splash_art.h"

namespace cards {
namespace {

using namespace splash_art;

// The art's pixel codes, from host/tools/make_workshop_splash_art.py, as palette colours.
constexpr uint8_t kPanelColors[16] = {ui::kWsPanel, ui::kWsGold,    ui::kWsGoldDim, ui::kWsSlot,
                                      ui::kWsScrew, ui::kWsScrewHi, ui::kWhite,     ui::kWsPanel,
                                      ui::kWsPanel, ui::kWsPanel,   ui::kWsPanel,   ui::kWsPanel,
                                      ui::kWsPanel, ui::kWsPanel,   ui::kWsPanel,   ui::kWsPanel};
// Code 2 isn't used: the label hole is clear, and the panel shows through it.
constexpr uint8_t kCardColors[4] = {0, ui::kWsCard, 0, ui::kWsCardEdge};

// The card goes in this far: the top, with its label, stands proud of the panel, as a
// real one does.
constexpr int kCardShowing = 24;
// It disappears into the slot halfway down the opening.
constexpr int kSlotMouth = kSlotY + kSlotHeight / 2;
constexpr int kCardLeft = kSlotX + (kSlotWidth - kCardWidth) / 2;
constexpr float kCardFrom = -kCardHeight - 2.0f;
constexpr float kCardTo = kSlotMouth - kCardShowing;
// It goes a little too far, and springs back: the click of it going home.
constexpr float kCardOvershoot = 2.0f;

// Timeline, in ms.
constexpr float kDropStart = 150.0f;
constexpr float kDropEnd = 650.0f;
constexpr float kClickEnd = 750.0f;
constexpr float kChaseStart = 800.0f;
constexpr float kChaseStep = 60.0f;  // one more LED on each step
constexpr float kFlashOff = kChaseStart + kLedCount * kChaseStep;
constexpr float kFlashOn = kFlashOff + 60.0f;
constexpr float kSettle = kFlashOn + 80.0f;

float clamp01(float v) { return std::min(1.0f, std::max(0.0f, v)); }
float progress(float t, float from, float to) { return clamp01((t - from) / (to - from)); }
float easeOut(float p) { return 1.0f - (1.0f - p) * (1.0f - p) * (1.0f - p); }

uint8_t code(const uint8_t* row, int x) {
  const uint8_t pair = row[x / 2];
  return (x % 2 == 0) ? static_cast<uint8_t>(pair >> 4) : static_cast<uint8_t>(pair & 0x0F);
}

// The name, as big as the wordmark it stands in for: the font at twice its size, a column
// closer together than usual so "Cardputer" fits on the panel.
constexpr int kNameAdvance = 11;
constexpr int kNameLine = 16;

void drawName(ui::Canvas& canvas, int y, const char* text) {
  char one[2] = {0, 0};
  for (int i = 0; text[i]; ++i) {
    one[0] = text[i];
    canvas.text(kNameX + i * kNameAdvance, y, one, ui::kWhite, ui::Font::Medium);
  }
}

void drawPanel(ui::Canvas& canvas) {
  for (int y = 0; y < kPanelHeight; ++y) {
    for (int x = 0; x < kPanelWidth; ++x) {
      canvas.pixel(kPanelX + x, kPanelY + y, kPanelColors[code(kPanel[y], x)]);
    }
  }
  // Where the panel has its wordmark.
  drawName(canvas, kNameY, "Workshop");
  drawName(canvas, kNameY + kNameLine, "Cardputer");
}

void disc(ui::Canvas& canvas, int cx, int cy, int r, uint8_t color) {
  for (int dy = -r; dy <= r; ++dy) {
    for (int dx = -r; dx <= r; ++dx) {
      if (dx * dx + dy * dy <= r * r + r) canvas.pixel(cx + dx, cy + dy, color);
    }
  }
}

void drawLed(ui::Canvas& canvas, int i, bool lit) {
  const int x = kLedX[i];
  const int y = kLedY[i];
  if (!lit) {
    disc(canvas, x, y, kLedRadius, ui::kWsLedOff);
    return;
  }
  disc(canvas, x, y, kLedRadius + 1, ui::kWsLedGlow);
  disc(canvas, x, y, kLedRadius, ui::kWsLedOn);
  // A glint, up and to the left.
  canvas.fillRect(x - kLedRadius / 2 - 1, y - kLedRadius / 2 - 1, 2, 2, ui::kWsLedHi);
}

bool ledLit(int i, float t) {
  if (t < kChaseStart) return false;
  if (t < kFlashOff) return t >= kChaseStart + static_cast<float>(i) * kChaseStep;
  if (t < kFlashOn) return false;
  if (t < kSettle) return true;
  return kLedLit[i];
}

// The card's top edge at `t`, in screen pixels.
float cardTop(float t) {
  if (t < kDropEnd) {
    // Falling, faster as it goes, to just past home.
    const float p = progress(t, kDropStart, kDropEnd);
    return kCardFrom + (kCardTo + kCardOvershoot - kCardFrom) * p * p;
  }
  return kCardTo + kCardOvershoot * (1.0f - easeOut(progress(t, kDropEnd, kClickEnd)));
}

void drawCard(ui::Canvas& canvas, int top) {
  // Whatever has gone into the slot is out of sight.
  canvas.setClip({0, 0, ui::Canvas::kWidth, kSlotMouth});
  for (int y = 0; y < kCardHeight; ++y) {
    for (int x = 0; x < kCardWidth; ++x) {
      const uint8_t c = code(kCard[y], x);
      if (c) canvas.pixel(kCardLeft + x, top + y, kCardColors[c]);
    }
  }
  canvas.clearClip();
}

}  // namespace

void WorkshopSplash::drawArt(ui::Canvas& canvas, float t) {
  drawPanel(canvas);
  for (int i = 0; i < kLedCount; ++i) drawLed(canvas, i, ledLit(i, t));
  if (t >= kDropStart) drawCard(canvas, static_cast<int>(std::floor(cardTop(t) + 0.5f)));
}

int WorkshopSplash::textTop() const { return kPanelY + kPanelHeight + 3; }

uint8_t WorkshopSplash::promptColor(bool bright) const {
  return bright ? ui::kWhite : ui::kWsGold;
}

}  // namespace cards
