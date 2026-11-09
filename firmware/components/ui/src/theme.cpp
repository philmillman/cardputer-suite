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
};

}  // namespace

Rgb paletteRgb(uint8_t index) { return index < kColorCount ? kPalette[index] : Rgb{0, 0, 0}; }

uint16_t paletteRgb565(uint8_t index) {
  const Rgb c = paletteRgb(index);
  return static_cast<uint16_t>(((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3));
}

}  // namespace ui
