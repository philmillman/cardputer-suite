#pragma once
#include "ui/theme.h"

namespace clack {

// Nautical artifacts' greys: near-black ink, off-white text, hairlines, and nothing else. So
// whatever a colour would have said, a word or a shape has to say as well.
const ui::Theme& theme();
// Makes every screen draw in them. Call before building the display's palette.
inline void applyTheme() { ui::setTheme(theme()); }

}  // namespace clack
