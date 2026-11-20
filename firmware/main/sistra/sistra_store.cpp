#include "sistra_store.h"

#include "nvs.h"
#include "nvs_flash.h"

namespace sistra_fw {
namespace {

constexpr const char* kNamespace = "sistra";
constexpr const char* kVolumeKey = "volume";
constexpr const char* kBrightnessKey = "bright";
constexpr const char* kWaitForKeyKey = "wait_key";

}  // namespace

esp_err_t storeBegin() {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    err = nvs_flash_init();
  }
  return err;
}

Settings loadSettings() {
  Settings settings;
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) return settings;
  uint8_t value = 0;
  if (nvs_get_u8(handle, kVolumeKey, &value) == ESP_OK) settings.volume = value;
  if (nvs_get_u8(handle, kBrightnessKey, &value) == ESP_OK && value >= ui::kMinBrightness &&
      value <= 100) {
    settings.brightness = value;
  }
  if (nvs_get_u8(handle, kWaitForKeyKey, &value) == ESP_OK) settings.waitForKey = value != 0;
  nvs_close(handle);
  return settings;
}

esp_err_t saveSettings(const Settings& settings) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err != ESP_OK) return err;
  err = nvs_set_u8(handle, kVolumeKey, settings.volume);
  if (err == ESP_OK) err = nvs_set_u8(handle, kBrightnessKey, settings.brightness);
  if (err == ESP_OK) err = nvs_set_u8(handle, kWaitForKeyKey, settings.waitForKey ? 1 : 0);
  if (err == ESP_OK) err = nvs_commit(handle);
  nvs_close(handle);
  return err;
}

}  // namespace sistra_fw
