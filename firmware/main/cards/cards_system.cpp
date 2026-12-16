#include "cards_system.h"

#include "cards_worker.h"
#include "eightmu.h"

#include <cstdio>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/battery.h"
#include "platform/firmware_slot.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "platform/usb_picoboot.h"
#include "soc/rtc_cntl_reg.h"
#include "ui/battery.h"

namespace wscards {
namespace {

constexpr uint32_t kSaveDelayMs = 2000;
constexpr int64_t kBatteryIntervalUs = 1000000;

}  // namespace

void CardsSystem::status(ui::SystemStatus& out) const {
  out = ui::SystemStatus{};
  // Always the host. The header shows it amber for any device and green for a Computer
  // that's ready to be written.
  out.usbRole = ui::UsbRole::Host;
  const platform::PicobootStatus usb = platform::usbPicobootStatus();
  out.hostAttached = usb.attached;
  out.hostMidi = usb.ready;
  out.vid = usb.vid;
  out.pid = usb.pid;
  out.hostErrors = usb.errors;

  out.stackUi = static_cast<int>(uxTaskGetStackHighWaterMark(nullptr));
  if (worker_) out.stackSequencer = worker_->stackFree();
  out.freeHeap = esp_get_free_heap_size();
  out.minFreeHeap = esp_get_minimum_free_heap_size();
  out.largestFreeBlock = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT));
  std::snprintf(out.sd, sizeof(out.sd), "%s", sd_);
  if (eightMu_) eightMu_->statusText(out.accessory, sizeof(out.accessory));

  const int64_t now = esp_timer_get_time();
  static ui::BatteryMonitor battery;
  static int64_t batteryAt = -kBatteryIntervalUs;
  if (now - batteryAt >= kBatteryIntervalUs) {
    // There's no computer on the port to say it's powered. A Workshop Computer on the
    // other end can power it all the same, which the monitor works out from the voltage.
    battery.update(platform::batteryMillivolts(), false);
    batteryAt = now;
  }
  out.batteryMv = battery.millivolts();
  out.batteryPercent = battery.percent();
  out.batteryState = battery.state();
  out.uptimeSeconds = static_cast<uint32_t>(now / 1000000);
}

void CardsSystem::setBrightness(uint8_t percent) {
  settings_.brightness = percent;
  applySettings();
  dirty_ = true;
  changedAt_ = static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void CardsSystem::setWaitForKey(bool on) {
  settings_.waitForKey = on;
  dirty_ = true;
  changedAt_ = static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void CardsSystem::applySettings() {
  display_.setBrightness(static_cast<uint8_t>(settings_.brightness * 255 / 100));
}

void CardsSystem::saveIfDue(uint32_t nowMs) {
  if (!dirty_ || nowMs - changedAt_ < kSaveDelayMs) return;
  dirty_ = false;
  saveSettings(settings_);
}

void CardsSystem::setSdStatus(const char* text) {
  // sdSelfTest's messages start with "SD: ", which the row label already says.
  if (std::strncmp(text, "SD: ", 4) == 0) text += 4;
  std::snprintf(sd_, sizeof(sd_), "%s", text);
}

void CardsSystem::runSdTest() {
  char message[32];
  platform::sdSelfTest(message, sizeof(message));
  setSdStatus(message);
}

const ui::OtherFirmware* CardsSystem::otherFirmware() const {
  // Workshop Cardputer is in ota_0, so the other slot is Bay Mud's. Flashed on its own
  // into a board's only slot, or with an older image left in factory, there's nothing to
  // go back to.
  static constexpr ui::OtherFirmware kBayMud{"Bay Mud", "Guitar Synth, Sequencer, LFO"};
  return platform::otherFirmwareSlot(platform::kBayMudImageName) ==
                 platform::FirmwareSlot::Factory
             ? &kBayMud
             : nullptr;
}

bool CardsSystem::switchFirmware() {
  const ui::OtherFirmware* other = otherFirmware();
  if (!other || platform::bootOtherFirmwareNext() != ESP_OK) return false;
  saveSettings(settings_);
  display_.fillScreen(TFT_BLACK);
  display_.setTextColor(TFT_WHITE, TFT_BLACK);
  display_.setCursor(8, 60);
  display_.print("Restarting into ");
  display_.print(other->name);
  vTaskDelay(pdMS_TO_TICKS(200));
  platform::usbHandBackToSerialJtag();
  esp_restart();
}

void CardsSystem::rebootToFlasher() {
  saveSettings(settings_);
  display_.fillScreen(TFT_BLUE);
  display_.setTextColor(TFT_WHITE, TFT_BLUE);
  display_.setCursor(8, 60);
  display_.print("Download mode. Flash now.");
  vTaskDelay(pdMS_TO_TICKS(200));
  // Gives the port back to the chip's own serial port, which its flasher uses.
  platform::usbHandBackToSerialJtag();
  REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
  esp_restart();
}

}  // namespace wscards
