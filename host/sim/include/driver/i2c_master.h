#pragma once
// The bus only answers to a probe (sim/src/platform.cpp): the drivers that use it are
// replaced.
#include <cstdint>

#include "esp_err.h"

using i2c_master_bus_handle_t = void*;

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t address, int timeoutMs);
