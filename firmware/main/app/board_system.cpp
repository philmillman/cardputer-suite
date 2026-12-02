#include "board_system.h"

#include <cstdio>
#include <cstring>

#include "engine.h"
#include "motion_task.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/battery.h"
#include "platform/firmware_slot.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "platform/usb_midi_host.h"
#include "soc/rtc_cntl_reg.h"
#include "storage.h"
#include "ui/battery.h"

namespace app {
namespace {

constexpr uint32_t kSaveDelayMs = 2000;
// Reading LittleFS usage walks the filesystem, so it isn't done on every redraw.
constexpr int64_t kDataInfoIntervalUs = 5000000;
// Once a second, for the charging step detection; the monitor smooths the number.
constexpr int64_t kBatteryIntervalUs = 1000000;

}  // namespace

void BoardSystem::status(ui::SystemStatus& out) const {
  out = ui::SystemStatus{};
  out.usbRole = settings_.usbRole;
  if (settings_.usbRole == ui::UsbRole::Host) {
    const platform::UsbHostStatus host = platform::usbMidiHostStatus();
    out.hostAttached = host.attached;
    out.hostMidi = host.midi;
    out.vid = host.vid;
    out.pid = host.pid;
    std::snprintf(out.product, sizeof(out.product), "%s", host.product);
    out.packetsIn = host.packetsIn;
    out.packetsOut = host.packetsOut;
    out.hostErrors = host.errors;
  } else {
    out.usbMounted = platform::usbMidiMounted();
  }

  const EngineStats engine = engineStats();
  out.usbEvents = engine.usbEvents;
  out.dinEvents = engine.dinEvents;
  out.audioRunning = engine.audioRunning;
  out.cpuAverage = engine.cpuAverage;
  out.cpuPeak = engine.cpuPeak;
  out.voices = engine.voices;
  out.underruns = engine.audioRunning ? audio().underruns() : 0;
  out.stackAudio = engine.stackAudio;
  out.stackSequencer = engine.stackSequencer;
  out.stackUi = static_cast<int>(uxTaskGetStackHighWaterMark(nullptr));

  out.freeHeap = esp_get_free_heap_size();
  out.minFreeHeap = esp_get_minimum_free_heap_size();
  std::snprintf(out.sd, sizeof(out.sd), "%s", sd_);

  static char data[32] = "";
  static int64_t dataAt = -kDataInfoIntervalUs;
  const int64_t now = esp_timer_get_time();
  if (now - dataAt >= kDataInfoIntervalUs) {
    describeData(data, sizeof(data));
    dataAt = now;
  }
  std::snprintf(out.storage, sizeof(out.storage), "%s", data);
  static ui::BatteryMonitor battery;
  static int64_t batteryAt = -kBatteryIntervalUs;
  if (now - batteryAt >= kBatteryIntervalUs) {
    // Set up by a computer means it's on USB power. In host mode the board powers the
    // other end instead.
    battery.update(platform::batteryMillivolts(), out.usbMounted);
    batteryAt = now;
  }
  out.batteryMv = battery.millivolts();
  out.batteryPercent = battery.percent();
  out.batteryState = battery.state();
  const MotionStatus motion = motionStatus();
  out.motionPresent = motion.present;
  out.motionRoll = static_cast<int>(motion.rollDegrees);
  out.motionPitch = static_cast<int>(motion.pitchDegrees);
  out.motionShake = motion.shake;
  std::snprintf(out.lastKey, sizeof(out.lastKey), "%s", lastKey_);
  out.uptimeSeconds = static_cast<uint32_t>(now / 1000000);
}

void BoardSystem::changed() {
  dirty_ = true;
  changedAt_ = static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void BoardSystem::setVolume(uint8_t reg) {
  settings_.volume = reg;
  audio().setVolumeRegister(reg);
  changed();
}

void BoardSystem::setBrightness(uint8_t percent) {
  settings_.brightness = percent;
  display_.setBrightness(static_cast<uint8_t>(percent * 255 / 100));
  changed();
}

void BoardSystem::setFastCc(bool on) {
  settings_.fastCc = on;
  engineSetFastCc(on);
  changed();
}

void BoardSystem::applySettings() {
  display_.setBrightness(static_cast<uint8_t>(settings_.brightness * 255 / 100));
  audio().setVolumeRegister(settings_.volume);
}

void BoardSystem::saveIfDue(uint32_t nowMs) {
  if (!dirty_ || nowMs - changedAt_ < kSaveDelayMs) return;
  dirty_ = false;
  saveSettings(settings_);
}

void BoardSystem::setLastKey(uint8_t row, uint8_t col) {
  std::snprintf(lastKey_, sizeof(lastKey_), "%u,%u", row, col);
}

void BoardSystem::setSdStatus(const char* text) {
  // sdSelfTest's messages start with "SD: ", which the row label already says.
  if (std::strncmp(text, "SD: ", 4) == 0) text += 4;
  std::snprintf(sd_, sizeof(sd_), "%s", text);
}

void BoardSystem::runSdTest() {
  char message[32];
  platform::sdSelfTest(message, sizeof(message));
  setSdStatus(message);
}

void BoardSystem::panic() { enginePanic(); }

void BoardSystem::levelMotion() { motionLevel(); }

void BoardSystem::restart(const char* message) {
  saveSettings(settings_);
  display_.fillScreen(TFT_BLACK);
  display_.setTextColor(TFT_WHITE, TFT_BLACK);
  display_.setCursor(8, 60);
  display_.print(message);
  vTaskDelay(pdMS_TO_TICKS(200));
  // So a computer sees the device leave, and the next start can claim the port again.
  platform::usbHandBackToSerialJtag();
  esp_restart();
}

void BoardSystem::requestUsbRole(ui::UsbRole role) {
  settings_.usbRole = role;
  restart(role == ui::UsbRole::Host ? "Restarting as USB host" : "Restarting as USB device");
}

void BoardSystem::requestMode(ui::Mode mode) {
  settings_.mode = mode;
  char message[40];
  std::snprintf(message, sizeof(message), "Restarting into %s", ui::modeName(mode));
  restart(message);
}

const ui::OtherFirmware* BoardSystem::otherFirmware() const {
  // Bay Mud is in factory, so the other slot is Workshop Cardputer's.
  static constexpr ui::OtherFirmware kWorkshop{"Workshop Cardputer",
                                               "Writes Workshop Computer cards"};
  return platform::otherFirmwareSlot(platform::kWorkshopImageName) ==
                 platform::FirmwareSlot::Ota0
             ? &kWorkshop
             : nullptr;
}

bool BoardSystem::switchFirmware() {
  const ui::OtherFirmware* other = otherFirmware();
  if (!other || platform::bootOtherFirmwareNext() != ESP_OK) return false;
  char message[40];
  std::snprintf(message, sizeof(message), "Restarting into %s", other->name);
  restart(message);
}

void BoardSystem::rebootToFlasher() {
  saveSettings(settings_);
  display_.fillScreen(TFT_BLUE);
  display_.setTextColor(TFT_WHITE, TFT_BLUE);
  display_.setCursor(8, 60);
  display_.print("Download mode. Flash now.");
  vTaskDelay(pdMS_TO_TICKS(200));
  platform::usbHandBackToSerialJtag();
  REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
  esp_restart();
}

}  // namespace app
