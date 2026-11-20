#pragma once
#include <cstdint>

#include "ui/screens.h"

namespace sistra {

// Sistra Cardputer's start-up screen: Sistra's logo from its records, a mint disc with
// SI / ST / RA stacked on it. The disc swells in, the letters come a row at a time, and wavy
// rings in coral and violet ripple out, like the line patterns on the covers.
class SistraSplash : public ui::SplashScreen {
 public:
  static constexpr uint32_t kAnimationMs = 1500;

 protected:
  void drawArt(ui::Canvas& canvas, float t) override;
  int textTop() const override;
  uint8_t promptColor(bool bright) const override;
};

}  // namespace sistra
