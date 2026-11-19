#include "ui/theme.h"

namespace ui {
namespace {

constexpr Rgb kPalette[kColorCount] = {
    {0x00, 0x00, 0x00},  // kBlack
    {0x0C, 0x0E, 0x13},  // kBg
    {0x1B, 0x1F, 0x29},  // kPanel
    {0x2C, 0x32, 0x42},  // kPanelHi
    {0x3C, 0x44, 0x58},  // kLine
    {0xEC, 0xE8, 0xDF},  // kText
    {0x8E, 0x93, 0xA2},  // kTextDim
    {0xFF, 0xB0, 0x20},  // kAccent
    {0x6E, 0x4C, 0x0E},  // kAccentDim
    {0x52, 0xD1, 0x7F},  // kGood
    {0xFF, 0xD0, 0x3A},  // kWarn
    {0xFF, 0x5A, 0x55},  // kBad
    {0x58, 0xC4, 0xF2},  // kInfo
    {0xFF, 0xFF, 0xFF},  // kWhite
    {0x1A, 0x47, 0x5C},  // kInfoDim
    {0xD9, 0x1F, 0x1A},  // kSkullRed
    {0xFF, 0x5C, 0x48},  // kSkullLight
    {0xFF, 0xD8, 0xD0},  // kSkullGloss
    {0x8E, 0x0F, 0x10},  // kSkullShade
    {0x4A, 0x06, 0x08},  // kSkullEdge
    {0x2A, 0x04, 0x06},  // kSkullInside
    {0x00, 0xFF, 0xC8},  // kMint, from the logo
    {0xC8, 0xFF, 0xF0},  // kMintLight
    {0x41, 0x40, 0x42},  // kWsPanel, from the Workshop Computer panel
    {0xD4, 0xAF, 0x37},  // kWsGold
    {0x8B, 0x78, 0x3D},  // kWsGoldDim
    {0x20, 0x1E, 0x1E},  // kWsSlot
    {0x32, 0x30, 0x31},  // kWsScrew
    {0x58, 0x59, 0x5B},  // kWsScrewHi
    {0x1D, 0x1D, 0x1B},  // kWsLedOff
    {0xF8, 0x00, 0x12},  // kWsLedOn
    {0xFF, 0x8A, 0x80},  // kWsLedHi
    {0x7A, 0x14, 0x1C},  // kWsLedGlow
    {0x27, 0x74, 0x3A},  // kWsCard, from the program card
    {0x1B, 0x52, 0x29},  // kWsCardEdge
    {0x72, 0xD3, 0xC2},  // kSiMint, from the logo and the album covers
    {0xC4, 0xF2, 0xE8},  // kSiMintHi
    {0x2F, 0x6E, 0x73},  // kSiMintDim
    {0xF2, 0x9C, 0x8E},  // kSiCoral
    {0x63, 0x5C, 0xC4},  // kSiViolet
    {0x26, 0x22, 0x5C},  // kSiIndigo
};

Rgb gColors[kColorCount];
bool gChanged[kColorCount] = {};

constexpr Theme kDefaultTheme = {
    kPalette[kBlack], kPalette[kBg],      kPalette[kPanel],     kPalette[kPanelHi],
    kPalette[kLine],  kPalette[kText],    kPalette[kTextDim],   kPalette[kAccent],
    kPalette[kAccentDim], kPalette[kGood], kPalette[kWarn],     kPalette[kBad],
    kPalette[kInfo],  kPalette[kWhite],   kPalette[kInfoDim],
};
Theme gTheme = kDefaultTheme;

}  // namespace

const Theme& defaultTheme() { return kDefaultTheme; }

const Theme& currentTheme() { return gTheme; }

void setTheme(const Theme& t) {
  gTheme = t;
  const Rgb roles[] = {t.black, t.bg,     t.panel, t.panelHi, t.line,  t.text, t.textDim, t.accent,
                       t.accentDim, t.good, t.warn,  t.bad,     t.info,  t.white, t.infoDim};
  static_assert(sizeof(roles) / sizeof(roles[0]) == kInfoDim + 1, "a colour per role");
  for (int i = 0; i <= kInfoDim; ++i) setColor(static_cast<uint8_t>(i), roles[i]);
}

Rgb paletteRgb(uint8_t index) {
  if (index >= kColorCount) return Rgb{0, 0, 0};
  return gChanged[index] ? gColors[index] : kPalette[index];
}

void setColor(uint8_t index, Rgb color) {
  if (index >= kColorCount) return;
  gColors[index] = color;
  gChanged[index] = true;
}

void resetTheme() {
  for (bool& c : gChanged) c = false;
  gTheme = kDefaultTheme;
}

uint16_t paletteRgb565(uint8_t index) {
  const Rgb c = paletteRgb(index);
  return static_cast<uint16_t>(((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3));
}

}  // namespace ui
