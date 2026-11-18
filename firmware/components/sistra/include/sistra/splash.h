#pragma once
#include <cstdint>

#include "ui/screens.h"

namespace sistra {

// Sistra Cardputer's start-up screen. A bronze sistrum, the rattle the firmware is named
// for, shakes: its jingles slide along their rods and rings spread out from it. Then the
// name comes in beside it, a letter at a time.
class SistraSplash : public ui::SplashScreen {
 public:
  static constexpr uint32_t kAnimationMs = 1500;

 protected:
  void drawArt(ui::Canvas& canvas, float t) override;
  int textTop() const override;
  uint8_t promptColor(bool bright) const override;
};

}  // namespace sistra
