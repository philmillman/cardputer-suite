#pragma once
#include <cstdint>

#include "esp_err.h"
#include "ui/settings.h"

namespace sistra_fw {

// Sistra Cardputer's own settings, in their own NVS namespace.
struct Settings {
  uint8_t volume = ui::kVolumeUnity;  // the codec's volume register
  uint8_t brightness = 50;            // percent
  bool waitForKey = true;             // the splash stays up until a key is pressed
};

esp_err_t storeBegin();
Settings loadSettings();
esp_err_t saveSettings(const Settings& settings);

}  // namespace sistra_fw
