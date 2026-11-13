#include "cards_store.h"

#include "nvs.h"
#include "nvs_flash.h"
#include "ui/settings.h"

namespace wscards {
namespace {

constexpr const char* kNamespace = "cards";
constexpr const char* kBrightnessKey = "bright";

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
  uint8_t brightness = 0;
  if (nvs_get_u8(handle, kBrightnessKey, &brightness) == ESP_OK &&
      brightness >= ui::kMinBrightness && brightness <= 100) {
    settings.brightness = brightness;
  }
  nvs_close(handle);
  return settings;
}

esp_err_t saveSettings(const Settings& settings) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err != ESP_OK) return err;
  err = nvs_set_u8(handle, kBrightnessKey, settings.brightness);
  if (err == ESP_OK) err = nvs_commit(handle);
  nvs_close(handle);
  return err;
}

}  // namespace wscards
