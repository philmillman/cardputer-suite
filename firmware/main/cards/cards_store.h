#pragma once
#include <cstdint>

#include "esp_err.h"

namespace wscards {

// Workshop Cardputer's own settings, in their own NVS namespace, so they and the Bay Mud
// app's survive flashing one firmware over the other.
struct Settings {
  uint8_t brightness = 50;  // percent
};

esp_err_t storeBegin();
Settings loadSettings();
esp_err_t saveSettings(const Settings& settings);

}  // namespace wscards
