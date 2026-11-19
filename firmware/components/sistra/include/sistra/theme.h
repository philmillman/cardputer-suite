#pragma once

#include "ui/theme.h"

namespace sistra {

// Sistra's colours, from its album covers: deep indigo and violet grounds, mint and teal,
// coral pink, and a little orange.
const ui::Theme& theme();
// Makes every screen draw in them. Call before building the display's palette.
inline void applyTheme() { ui::setTheme(theme()); }

}  // namespace sistra
