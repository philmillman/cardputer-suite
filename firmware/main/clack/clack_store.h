#pragma once
#include <cstdint>

#include "esp_err.h"
#include "ui/settings.h"

namespace clack_fw {

// Clackputer's own settings, in their own NVS namespace. Songs keep theirs in their files.
struct Settings {
  uint8_t volume = ui::kVolumeUnity;  // the codec's volume register
  uint8_t brightness = 50;            // percent
  bool waitForKey = true;             // the splash stays up until a key is pressed
};

// After app::settingsBegin().
Settings loadSettings();
esp_err_t saveSettings(const Settings& settings);

}  // namespace clack_fw
