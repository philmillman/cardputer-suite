#pragma once
#include "driver/i2c_master.h"
#include "esp_err.h"

namespace platform {

// The ES8311, TCA8418 and BMI270 share one bus. Safe to call more than once.
i2c_master_bus_handle_t i2cBus();
// Frees the bus and its pins, for a board that turns out to have none (the original
// Cardputer uses GPIO8 and GPIO9 for its keyboard). Fails while a device is on it.
esp_err_t i2cBusRelease();

}  // namespace platform
