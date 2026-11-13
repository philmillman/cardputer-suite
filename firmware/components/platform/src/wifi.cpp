#include "platform/wifi.h"

#include <atomic>
#include <cstdlib>
#include <cstring>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

namespace platform {
namespace {

constexpr const char* kTag = "wifi";

// Event group bits, as in M5Stack's firmware, with the station example's fail bit.
constexpr EventBits_t kStartedBit = BIT0;
constexpr EventBits_t kConnectedBit = BIT1;  // got an IP address
constexpr EventBits_t kFailedBit = BIT2;     // out of tries
constexpr EventBits_t kDisconnectedBit = BIT3;
constexpr uint32_t kStartWaitMs = 3000;
constexpr uint32_t kDisconnectWaitMs = 3000;
constexpr int kScanRecords = 20;

EventGroupHandle_t gEvents = nullptr;
bool gInited = false;  // only touched by the worker task

// Shared by the event task, the worker task and the UI.
std::atomic<bool> gStarted{false};
std::atomic<bool> gConnected{false};
// True while wifiConnect is waiting, so a drop at any other time isn't retried.
std::atomic<bool> gConnecting{false};
std::atomic<bool> gAssociated{false};
std::atomic<int> gTries{0};
std::atomic<int> gRetries{0};
std::atomic<int> gReason{0};

portMUX_TYPE gLock = portMUX_INITIALIZER_UNLOCKED;
char gSsid[33] = "";  // guarded by gLock

void setSsid(const char* ssid) {
  taskENTER_CRITICAL(&gLock);
  std::strncpy(gSsid, ssid, sizeof(gSsid) - 1);
  gSsid[sizeof(gSsid) - 1] = '\0';
  taskEXIT_CRITICAL(&gLock);
}

void onWifiEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == WIFI_EVENT) {
    switch (id) {
      case WIFI_EVENT_STA_START:
        xEventGroupSetBits(gEvents, kStartedBit);
        break;
      case WIFI_EVENT_STA_STOP:
        gStarted = false;
        gConnected = false;
        xEventGroupClearBits(gEvents, kStartedBit | kConnectedBit);
        break;
      case WIFI_EVENT_STA_CONNECTED:
        gAssociated = true;
        break;
      case WIFI_EVENT_STA_DISCONNECTED: {
        auto* event = static_cast<wifi_event_sta_disconnected_t*>(data);
        gReason = event->reason;
        gConnected = false;
        gAssociated = false;
        xEventGroupClearBits(gEvents, kConnectedBit);
        if (gConnecting) {
          // The station example's retry: try again until the tries run out.
          if (++gRetries < gTries) {
            esp_wifi_connect();
          } else {
            xEventGroupSetBits(gEvents, kFailedBit);
          }
        }
        xEventGroupSetBits(gEvents, kDisconnectedBit);
        break;
      }
      default:
        break;
    }
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    gConnected = true;
    xEventGroupSetBits(gEvents, kConnectedBit);
  }
}

// One-time setup, in the order M5Stack's wifiInit does it. NVS is already up.
esp_err_t init() {
  if (gInited) return ESP_OK;
  esp_err_t err = esp_netif_init();
  if (err != ESP_OK) return err;
  err = esp_event_loop_create_default();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;  // the loop may exist
  if (!esp_netif_create_default_wifi_sta()) return ESP_FAIL;

  wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
  err = esp_wifi_init(&config);
  if (err != ESP_OK) return err;
  err = esp_wifi_set_mode(WIFI_MODE_STA);
  if (err != ESP_OK) return err;

  if (!gEvents) gEvents = xEventGroupCreate();
  if (!gEvents) return ESP_ERR_NO_MEM;
  err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onWifiEvent, nullptr,
                                            nullptr);
  if (err != ESP_OK) return err;
  err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onWifiEvent, nullptr,
                                            nullptr);
  if (err != ESP_OK) return err;
  gInited = true;
  return ESP_OK;
}

WifiFailure classify(int reason, int retries, bool associated) {
  switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
      return WifiFailure::NotFound;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
      return WifiFailure::WrongPassword;
    case WIFI_REASON_AUTH_EXPIRE:
      // A single expiry can be a weak signal; repeated, it's the usual wrong-password sign.
      if (retries >= 2) return WifiFailure::WrongPassword;
      break;
    default:
      break;
  }
  return associated ? WifiFailure::NoAddress : WifiFailure::Other;
}

}  // namespace

esp_err_t wifiStart() {
  esp_err_t err = init();
  if (err != ESP_OK) {
    ESP_LOGE(kTag, "init failed: %s", esp_err_to_name(err));
    return err;
  }
  if (gStarted) return ESP_OK;
  err = esp_wifi_start();
  if (err != ESP_OK) {
    ESP_LOGE(kTag, "start failed: %s", esp_err_to_name(err));
    return err;
  }
  EventBits_t bits = xEventGroupWaitBits(gEvents, kStartedBit, pdFALSE, pdFALSE,
                                         pdMS_TO_TICKS(kStartWaitMs));
  if (!(bits & kStartedBit)) return ESP_ERR_TIMEOUT;
  gStarted = true;
  return ESP_OK;
}

void wifiStop() {
  if (!gInited || !gStarted) return;
  gConnecting = false;
  esp_wifi_disconnect();
  esp_wifi_stop();
  gStarted = false;
  gConnected = false;
  gAssociated = false;
  xEventGroupClearBits(gEvents, kStartedBit | kConnectedBit | kFailedBit);
  setSsid("");
}

bool wifiStarted() { return gStarted; }

int wifiScan(WifiNetwork* out, int capacity) {
  if (!out || capacity <= 0) return -1;
  if (wifiStart() != ESP_OK) return -1;

  // Blocks until the scan is done.
  esp_err_t err = esp_wifi_scan_start(nullptr, true);
  if (err != ESP_OK) {
    ESP_LOGW(kTag, "scan failed: %s", esp_err_to_name(err));
    return -1;
  }
  uint16_t found = 0;
  esp_wifi_scan_get_ap_num(&found);
  uint16_t count = found < kScanRecords ? found : kScanRecords;
  auto* records = static_cast<wifi_ap_record_t*>(std::calloc(kScanRecords, sizeof(wifi_ap_record_t)));
  if (!records) {
    esp_wifi_clear_ap_list();
    return -1;
  }
  // Also frees the driver's list, so call it even when the count is zero.
  err = esp_wifi_scan_get_ap_records(&count, records);
  if (err != ESP_OK) {
    ESP_LOGW(kTag, "scan results failed: %s", esp_err_to_name(err));
    std::free(records);
    return -1;
  }

  // Strongest first, as M5Stack sorts them, then each name once.
  for (int i = 1; i < count; i++) {
    wifi_ap_record_t held = records[i];
    int j = i - 1;
    while (j >= 0 && records[j].rssi < held.rssi) {
      records[j + 1] = records[j];
      j--;
    }
    records[j + 1] = held;
  }
  int n = 0;
  for (int i = 0; i < count && n < capacity; i++) {
    const char* ssid = reinterpret_cast<const char*>(records[i].ssid);
    if (ssid[0] == '\0') continue;
    bool seen = false;
    for (int k = 0; k < n && !seen; k++) seen = std::strncmp(out[k].ssid, ssid, 32) == 0;
    if (seen) continue;
    std::strncpy(out[n].ssid, ssid, sizeof(out[n].ssid) - 1);
    out[n].ssid[sizeof(out[n].ssid) - 1] = '\0';
    out[n].rssi = records[i].rssi;
    out[n].open = records[i].authmode == WIFI_AUTH_OPEN;
    n++;
  }
  std::free(records);
  return n;
}

WifiFailure wifiConnect(const char* ssid, const char* password, int tries, uint32_t timeoutMs) {
  if (!ssid || !ssid[0]) return WifiFailure::Other;
  if (!password) password = "";
  if (tries < 1) tries = 1;
  if (wifiStart() != ESP_OK) return WifiFailure::Other;

  gConnecting = false;
  if (gConnected) wifiDisconnect();

  wifi_config_t config = {};
  std::strncpy(reinterpret_cast<char*>(config.sta.ssid), ssid, sizeof(config.sta.ssid) - 1);
  std::strncpy(reinterpret_cast<char*>(config.sta.password), password,
               sizeof(config.sta.password) - 1);
  // The station example's threshold: WPA2 or better when there's a password.
  config.sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
  config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

  xEventGroupClearBits(gEvents, kConnectedBit | kFailedBit | kDisconnectedBit);
  gTries = tries;
  gRetries = 0;
  gReason = 0;
  gAssociated = false;
  gConnecting = true;

  esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
  if (err == ESP_OK) err = esp_wifi_connect();
  std::memset(&config, 0, sizeof(config));  // the password is not kept around
  if (err != ESP_OK) {
    gConnecting = false;
    ESP_LOGW(kTag, "connect failed: %s", esp_err_to_name(err));
    return WifiFailure::Other;
  }

  EventBits_t bits = xEventGroupWaitBits(gEvents, kConnectedBit | kFailedBit, pdFALSE, pdFALSE,
                                         pdMS_TO_TICKS(timeoutMs));
  if (bits & kConnectedBit) {
    gConnecting = false;
    setSsid(ssid);
    ESP_LOGI(kTag, "connected, %d dBm", wifiRssi());
    return WifiFailure::None;
  }
  // Failed, or ran out of time: stop any retry still going, then say why.
  gConnecting = false;
  int reason = gReason;
  int retries = gRetries;
  bool associated = gAssociated;
  esp_wifi_disconnect();
  xEventGroupWaitBits(gEvents, kDisconnectedBit, pdFALSE, pdFALSE, pdMS_TO_TICKS(500));
  WifiFailure failure = classify(reason, retries, associated);
  ESP_LOGW(kTag, "join failed, reason %d", reason);
  return failure;
}

void wifiDisconnect() {
  if (!gStarted) return;
  gConnecting = false;
  bool was = gConnected;
  xEventGroupClearBits(gEvents, kConnectedBit | kDisconnectedBit);
  esp_wifi_disconnect();
  // As M5Stack's wifiDisconnect does, wait for the event so a late one isn't mistaken for
  // the next join's.
  if (was) {
    xEventGroupWaitBits(gEvents, kDisconnectedBit, pdFALSE, pdFALSE,
                        pdMS_TO_TICKS(kDisconnectWaitMs));
  }
  gConnected = false;
  setSsid("");
}

bool wifiConnected() { return gConnected; }

void wifiSsid(char* out, int size) {
  if (!out || size <= 0) return;
  taskENTER_CRITICAL(&gLock);
  std::strncpy(out, gConnected ? gSsid : "", size - 1);
  taskEXIT_CRITICAL(&gLock);
  out[size - 1] = '\0';
}

int wifiRssi() {
  if (!gConnected) return 0;
  wifi_ap_record_t ap;
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return 0;
  return ap.rssi;
}

}  // namespace platform
