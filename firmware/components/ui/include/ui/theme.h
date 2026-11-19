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
  // Sistra Cardputer's splash: its logo, a mint disc, and rings in its albums' colours.
  kSiMint,
  kSiMintHi,
  kSiMintDim,
  kSiCoral,
  kSiViolet,
  kSiIndigo,
  kColorCount,
};

struct Rgb {
  uint8_t r, g, b;
};

// Indexes past kColorCount come back black.
Rgb paletteRgb(uint8_t index);
uint16_t paletteRgb565(uint8_t index);

// The colours every screen is drawn in. Screens only name the roles (kBg, kAccent and so
// on), so a firmware with its own look gives a Theme before building its display's palette,
// and the same screens draw in its colours. The splash colours stay their own.
struct Theme {
  Rgb black;      // under everything, and text on accent fills
  Rgb bg;         // the page
  Rgb panel;      // boxes and empty cells
  Rgb panelHi;    // the selected row, the header
  Rgb line;       // rules and borders
  Rgb text;
  Rgb textDim;
  Rgb accent;     // the header's pill, what's selected, what's playing
  Rgb accentDim;
  Rgb good;
  Rgb warn;
  Rgb bad;
  Rgb info;
  Rgb white;
  Rgb infoDim;
};

// Bay Mud's, which Workshop Cardputer uses too.
const Theme& defaultTheme();
void setTheme(const Theme& theme);
const Theme& currentTheme();
// One colour, past what a Theme covers. resetTheme() undoes both.
void setColor(uint8_t index, Rgb color);
void resetTheme();

// docs/bringup.md: text right against the screen edge is hard to read.
constexpr int kMargin = 4;
constexpr int kHeaderHeight = 14;
constexpr int kBodyTop = kHeaderHeight + 2;

}  // namespace ui
