#pragma once
#include <cstdint>

#include "ui/screens.h"

namespace clack {

// Clackputer's start-up screen: the nautical artifacts mark, an anchor hung upside down. It
// goes down like a key and springs back, and the name is typed out under it.
class ClackSplash : public ui::SplashScreen {
 public:
  static constexpr uint32_t kAnimationMs = 1300;

 protected:
  void drawArt(ui::Canvas& canvas, float t) override;
  int textTop() const override;
  uint8_t promptColor(bool bright) const override;
};

}  // namespace clack
