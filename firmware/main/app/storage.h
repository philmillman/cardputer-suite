#pragma once
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "ui/profiles.h"
#include "ui/settings.h"

namespace app {

constexpr const char* kDataMountPoint = "/data";

// NVS, for settings. Erases and starts over if the partition is from an older layout.
esp_err_t settingsBegin();
ui::Settings loadSettings();
esp_err_t saveSettings(const ui::Settings& settings);

// Small blobs in NVS, by key. Load returns the size read, or -1.
int loadBlob(const char* key, uint8_t* out, int capacity);
esp_err_t saveBlob(const char* key, const uint8_t* data, int size);

// The LittleFS partition for presets and projects. Formats it on first use.
esp_err_t dataBegin();
// e.g. "12K of 1984K used", or why it isn't mounted.
void describeData(char* out, size_t size);
// Whole files under kDataMountPoint. Load returns the size read, or -1. Save writes a
// temporary file and renames it over the old one, so a power cut can't leave half a file.
int loadFile(const char* name, uint8_t* out, int capacity);
// The size of a file under kDataMountPoint, or -1 if there isn't one.
int dataFileSize(const char* name);
esp_err_t saveFile(const char* name, const uint8_t* data, int size);
esp_err_t removeFile(const char* name);

// Adds the profiles in /sd/profiles/*.txt to the library, in name order. Returns how many
// loaded. A file that can't be read is described in `error`, if there is one.
int loadProfiles(ui::ProfileLibrary& library, char* error, size_t errorSize);

}  // namespace app
