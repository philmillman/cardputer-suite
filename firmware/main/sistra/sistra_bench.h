#pragma once

#include "sistra/engine.h"
#include "sistra/pool.h"

namespace sistra_fw {

// The `sistra-bench` build's measurement of the engine on the board. It runs on the audio
// task before the first block, with voices reading the pool's own samples from flash, and
// logs what each load costs as a share of a 2ms block. The engine is left prepared.
void benchEngine(sistra::Engine& engine, const sistra::Pool& pool);

}  // namespace sistra_fw
