#pragma once
#include <cstdint>

// Counts at the board's 240MHz from the desktop's clock, so CPU load reads as a share of
// the board's time budget spent on this computer.
uint32_t esp_cpu_get_cycle_count();
