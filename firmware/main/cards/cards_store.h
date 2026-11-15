#pragma once
#include <cstdint>

#include "esp_err.h"

namespace wscards {

// Workshop Cardputer's own settings, in their own NVS namespace, so they and the Bay Mud
// app's survive flashing one firmware over the other.
struct Settings {
  uint8_t brightness = 50;  // percent
  bool waitForKey = true;  // the splash stays up until a key is pressed
};

// The WiFi network joined last, kept as M5Stack's own firmware keeps it: in NVS, saved
// once a join has worked.
struct WifiLogin {
  char ssid[33] = "";
  char password[64] = "";
};

esp_err_t storeBegin();
Settings loadSettings();
esp_err_t saveSettings(const Settings& settings);
// False when no network has been remembered.
bool loadWifi(WifiLogin& out);
esp_err_t saveWifi(const WifiLogin& login);

}  // namespace wscards
