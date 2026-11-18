#pragma once
#include <cstdint>

namespace ui {

// Palette indexes. The framebuffer stores one of these per pixel, and the display
// converts them to RGB565 as it sends each frame. These colours are a placeholder
// until the branded look is designed.
enum Color : uint8_t {
  kBlack,
  kBg,
  kPanel,
  kPanelHi,
  kLine,
  kText,
  kTextDim,
  kAccent,
  kAccentDim,
  kGood,
  kWarn,
  kBad,
  kInfo,
  kWhite,
  kInfoDim,
  // The splash art.
  kSkullRed,
  kSkullLight,
  kSkullGloss,
  kSkullShade,
  kSkullEdge,
  kSkullInside,
  kMint,
  kMintLight,
  // Workshop Cardputer's splash: a Workshop Computer panel and a program card.
  kWsPanel,
  kWsGold,
  kWsGoldDim,
  kWsSlot,
  kWsScrew,
  kWsScrewHi,
  kWsLedOff,
  kWsLedOn,
  kWsLedHi,
  kWsLedGlow,
  kWsCard,
  kWsCardEdge,
  // Sistra Cardputer's splash: a bronze sistrum and the rings it sends out.
  kSiBronze,
  kSiBronzeHi,
  kSiBronzeDim,
  kSiRing,
  kSiRingDim,
  kColorCount,
};

struct Rgb {
  uint8_t r, g, b;
};

// Indexes past kColorCount come back black.
Rgb paletteRgb(uint8_t index);
uint16_t paletteRgb565(uint8_t index);

// docs/bringup.md: text right against the screen edge is hard to read.
constexpr int kMargin = 4;
constexpr int kHeaderHeight = 14;
constexpr int kBodyTop = kHeaderHeight + 2;

}  // namespace ui
