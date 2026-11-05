#pragma once
#include "driver/i2c_master.h"

namespace platform {

// The ES8311, TCA8418 and BMI270 share one bus. Safe to call more than once.
i2c_master_bus_handle_t i2cBus();

}  // namespace platform
