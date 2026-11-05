#include "synth/dsp_tables.h"

#include <cmath>

namespace synth {

float gSineTable[kSineTableSize + 1];

void initDspTables() {
  static bool done = false;
  if (done) return;
  for (int i = 0; i <= kSineTableSize; ++i) {
    gSineTable[i] = std::sin(2.0f * kPi * static_cast<float>(i) / kSineTableSize);
  }
  done = true;
}

}  // namespace synth
