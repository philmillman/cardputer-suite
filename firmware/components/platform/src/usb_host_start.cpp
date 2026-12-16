#include "platform/usb_host_start.h"

#include <mutex>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb/usb_host.h"

namespace platform {
namespace {

std::mutex gStartLock;
bool gStarted = false;
esp_err_t gResult = ESP_OK;

void daemonTask(void*) {
  for (;;) {
    uint32_t flags = 0;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
  }
}

}  // namespace

esp_err_t usbHostStart() {
  std::lock_guard<std::mutex> lock(gStartLock);
  if (gStarted) return gResult;
  gStarted = true;

  usb_host_config_t host = {};
  host.skip_phy_setup = false;
  host.intr_flags = ESP_INTR_FLAG_LEVEL1;
  gResult = usb_host_install(&host);
  if (gResult != ESP_OK) return gResult;

  if (xTaskCreatePinnedToCore(daemonTask, "usb_host", 4096, nullptr, 16, nullptr, 0) != pdPASS) {
    gResult = ESP_ERR_NO_MEM;
  }
  return gResult;
}

}  // namespace platform
