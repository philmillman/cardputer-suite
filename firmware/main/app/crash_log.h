#pragma once
#include <cstddef>

namespace app {

// What the last crash was, kept across the restart, for boards with no log port (USB host
// mode, release builds). Fills up to two short lines for the splash, like
// "ESP_ERR_INVALID_STATE hub.c:475" and "pc 42012345 4200abcd 42001111", and returns how
// many it filled. The PCs decode with addr2line against the build's firmware.elf. Clears
// the record, so each crash is shown once.
int takeCrashLines(char* first, char* second, size_t size);

}  // namespace app
