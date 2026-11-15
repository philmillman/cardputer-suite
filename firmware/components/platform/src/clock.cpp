#include "platform/clock.h"

#include <ctime>

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "freertos/FreeRTOS.h"

namespace platform {
namespace {

constexpr const char* kTag = "clock";
// Anything before this is the clock counting up from zero, not the time.
constexpr time_t kEarliestReal = 1735689600;  // 2025-01-01
bool gSntpStarted = false;  // only touched by the worker task

}  // namespace

bool clockIsSet() { return std::time(nullptr) >= kEarliestReal; }

bool clockSyncFromNetwork(uint32_t waitMs) {
  if (!gSntpStarted) {
    // Started once and left running: it keeps the time right on later joins too.
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    const esp_err_t err = esp_netif_sntp_init(&config);
    if (err != ESP_OK) {
      ESP_LOGW(kTag, "SNTP didn't start: %s", esp_err_to_name(err));
      return clockIsSet();
    }
    gSntpStarted = true;
  }
  if (clockIsSet()) return true;
  if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(waitMs)) != ESP_OK && !clockIsSet()) {
    ESP_LOGW(kTag, "no time from the network after %lu ms", static_cast<unsigned long>(waitMs));
    return false;
  }
  const time_t now = std::time(nullptr);
  char text[32];
  std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", std::gmtime(&now));
  ESP_LOGI(kTag, "time set: %s UTC", text);
  return true;
}

}  // namespace platform
