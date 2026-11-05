#pragma once
#include <cstdint>

namespace synth {

constexpr float kPi = 3.14159265358979f;
constexpr int kSineTableSize = 1024;

extern float gSineTable[kSineTableSize + 1];
void initDspTables();

// t is a fraction of a cycle in 0..1. Linear interpolation over the table.
inline float sineLookup(float t) {
  const float pos = t * static_cast<float>(kSineTableSize);
  int i = static_cast<int>(pos);
  if (i >= kSineTableSize) i = kSineTableSize - 1;
  const float frac = pos - static_cast<float>(i);
  return gSineTable[i] + (gSineTable[i + 1] - gSineTable[i]) * frac;
}

}  // namespace synth
