#include "storage.h"

#include <cstdio>

#include "esp_littlefs.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace app {
namespace {

constexpr const char* kNamespace = "baymud";
constexpr const char* kSettingsKey = "settings";
constexpr const char* kDataPartition = "storage";

esp_err_t gDataError = ESP_ERR_INVALID_STATE;

}  // namespace

esp_err_t settingsBegin() {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    err = nvs_flash_init();
  }
  return err;
}

ui::Settings loadSettings() {
  ui::Settings settings;
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) return settings;
  uint8_t blob[32];
  size_t size = sizeof(blob);
  if (nvs_get_blob(handle, kSettingsKey, blob, &size) == ESP_OK) {
    ui::decodeSettings(blob, static_cast<int>(size), settings);
  }
  nvs_close(handle);
  return settings;
}

esp_err_t saveSettings(const ui::Settings& settings) {
  uint8_t blob[ui::kSettingsBlobSize];
  const int size = ui::encodeSettings(settings, blob, sizeof(blob));
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err != ESP_OK) return err;
  err = nvs_set_blob(handle, kSettingsKey, blob, static_cast<size_t>(size));
  if (err == ESP_OK) err = nvs_commit(handle);
  nvs_close(handle);
  return err;
}

esp_err_t dataBegin() {
  esp_vfs_littlefs_conf_t conf = {};
  conf.base_path = kDataMountPoint;
  conf.partition_label = kDataPartition;
  conf.format_if_mount_failed = true;  // internal flash, so nothing of the user's is lost
  gDataError = esp_vfs_littlefs_register(&conf);
  return gDataError;
}

void describeData(char* out, size_t size) {
  if (gDataError != ESP_OK) {
    std::snprintf(out, size, "%s", esp_err_to_name(gDataError));
    return;
  }
  size_t total = 0;
  size_t used = 0;
  if (esp_littlefs_info(kDataPartition, &total, &used) != ESP_OK) {
    std::snprintf(out, size, "unreadable");
    return;
  }
  std::snprintf(out, size, "%uK of %uK used", static_cast<unsigned>(used / 1024),
                static_cast<unsigned>(total / 1024));
}

}  // namespace app
