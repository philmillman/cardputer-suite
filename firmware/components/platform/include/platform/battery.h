#pragma once
#include "esp_err.h"

namespace platform {

// The battery's voltage, read through a 2:1 divider on GPIO10 (ADC1 channel 9).
esp_err_t batteryBegin();
// In millivolts, averaged over a few samples. 0 if batteryBegin failed.
int batteryMillivolts();

}  // namespace platform
