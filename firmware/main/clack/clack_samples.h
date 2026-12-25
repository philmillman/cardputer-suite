#pragma once
#include <cstdint>

// The built-in sounds, components/clack/assets/samples.bin, as part of the program: on the
// board they're read straight from flash (clack_samples.S).
extern "C" const uint8_t clack_samples_start[];
extern "C" const uint8_t clack_samples_end[];
