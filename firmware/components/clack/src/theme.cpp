#include "clack/theme.h"

namespace clack {

const ui::Theme& theme() {
  static constexpr ui::Rgb kInk{0x0A, 0x0A, 0x0A};
  static constexpr ui::Rgb kSurface{0x1A, 0x1A, 0x1A};
  static constexpr ui::Rgb kSelection{0x2B, 0x2B, 0x2B};
  static constexpr ui::Rgb kHairline{0x33, 0x33, 0x33};
  static constexpr ui::Rgb kMuted{0x88, 0x88, 0x88};
  static constexpr ui::Rgb kPaper{0xE8, 0xE8, 0xE8};
  static constexpr ui::Rgb kSoft{0xB8, 0xB8, 0xB8};
  static constexpr ui::Theme kTheme = {
      kInk,        // black
      kInk,        // bg
      kSurface,    // panel
      kSelection,  // panelHi
      kHairline,   // line
      kPaper,      // text
      kMuted,      // textDim
      kPaper,      // accent
      kMuted,      // accentDim
      kPaper,      // good
      kSoft,       // warn
      kPaper,      // bad
      kSoft,       // info
      kPaper,      // white
      kHairline,   // infoDim
  };
  return kTheme;
}

}  // namespace clack
