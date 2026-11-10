#pragma once
#include <cstdint>

#include "seq/project.h"

namespace seq {

// A project as bytes, for saving. Only the steps in use are written, so a sparse project
// is a few KB rather than the 27KB it takes in RAM. Every field is written on its own, so
// the format doesn't depend on struct layout.

// Returns the size of the encoding. Writes it to `out` only if `capacity` is enough, so
// call once with nullptr to size a buffer.
int encodeProject(const Project& project, uint8_t* out, int capacity);

// Returns false for anything that isn't a valid project. With `out` null, it only checks,
// so a file can be checked before the live project is touched.
bool decodeProject(const uint8_t* data, int size, Project* out);

}  // namespace seq
