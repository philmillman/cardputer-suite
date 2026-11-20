#pragma once
#include <cstdint>

#include "sistra/project.h"

namespace sistra {

// A project as bytes, for its file on the SD card. Only the used steps and locks are
// written, and every field on its own, so the format doesn't depend on struct layout.
// The magic is "SIST".

// Returns the size. Writes to `out` only when `capacity` is enough, so call once with
// nullptr to size the buffer.
int encodeProject(const Project& project, uint8_t* out, int capacity);
// False for anything that isn't a whole, valid project. With `out` null it only checks,
// so a file can be checked before the live project is touched.
bool decodeProject(const uint8_t* data, int size, Project* out);

// Step lengths a track can have, in ticks.
constexpr int kStepTickChoices = 9;
extern const uint8_t kStepTicks[kStepTickChoices];
const char* stepTicksName(uint8_t ticks);

}  // namespace sistra
