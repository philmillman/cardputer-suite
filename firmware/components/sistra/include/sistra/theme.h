#pragma once

#include "ui/theme.h"

namespace sistra {

// Sistra's colours, from its album covers: mint and teal, coral pink, periwinkle and violet,
// and a little orange, on black with panels of the covers' darkest indigo.
const ui::Theme& theme();
// Makes every screen draw in them. Call before building the display's palette.
inline void applyTheme() { ui::setTheme(theme()); }

}  // namespace sistra
