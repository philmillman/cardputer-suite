#pragma once
#include <cstdint>

namespace platform {

// The Cardputer has no clock that keeps time while it's off, so the time starts at zero
// on every power-on and FAT stamps what it writes 1 January 1980. Once WiFi is up this
// asks a time server (SNTP) for the time, and from then on files on the SD card get real
// dates. The time is UTC: the board doesn't know where it is.
//
// Waits up to `waitMs` for an answer, from a worker task. True when the clock is set,
// now or from before. Call it only while connected.
bool clockSyncFromNetwork(uint32_t waitMs);
bool clockIsSet();

}  // namespace platform
