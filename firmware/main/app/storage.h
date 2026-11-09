#pragma once
#include <cstddef>

#include "esp_err.h"
#include "ui/settings.h"

namespace app {

constexpr const char* kDataMountPoint = "/data";

// NVS, for settings. Erases and starts over if the partition is from an older layout.
esp_err_t settingsBegin();
ui::Settings loadSettings();
esp_err_t saveSettings(const ui::Settings& settings);

// The LittleFS partition for presets and projects. Formats it on first use.
esp_err_t dataBegin();
// e.g. "12K of 1984K used", or why it isn't mounted.
void describeData(char* out, size_t size);

}  // namespace app
