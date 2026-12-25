#pragma once
#include "clack/engine.h"
#include "clack/looper.h"
#include "clack/params.h"
#include "clack/samples.h"

namespace clack_fw {

// Measures the engine and the looper on the board and logs what share of an audio block's
// time each load takes. Leaves a new song. Only the clack-bench build calls it, from the
// audio task before it starts.
void benchEngine(const clack::SampleBank& bank, clack::Engine& engine, clack::Looper& looper,
                 clack::Params& params);

}  // namespace clack_fw
