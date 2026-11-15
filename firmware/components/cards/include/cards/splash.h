#pragma once
#include <cstdint>

#include "ui/screens.h"

namespace cards {

// Workshop Cardputer's start-up screen: the bottom of a Workshop Computer panel. A program
// card drops into the slot, and the six LEDs come on one by one, flash, and settle on the
// panel's own pattern. Status and errors show underneath, as for any splash.
class WorkshopSplash : public ui::SplashScreen {
 public:
  static constexpr uint32_t kAnimationMs = 1400;

 protected:
  void drawArt(ui::Canvas& canvas, float t) override;
  int textTop() const override;
  uint8_t promptColor(bool bright) const override;
};

}  // namespace cards
