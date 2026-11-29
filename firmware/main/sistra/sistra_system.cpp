#include "sistra_system.h"

#include <cstdio>
#include <cstring>

#include "../app/motion_task.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/battery.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "sistra_engine.h"
#include "soc/rtc_cntl_reg.h"
#include "ui/battery.h"

namespace sistra_fw {
namespace {

constexpr uint32_t kSaveDelayMs = 2000;
constexpr int64_t kBatteryIntervalUs = 1000000;

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

}  // namespace

void SistraSystem::status(ui::SystemStatus& out) const {
  out = ui::SystemStatus{};
  out.usbRole = ui::UsbRole::Device;
  out.usbMounted = platform::usbMidiMounted();

  const EngineStats engine = engineStats();
  out.usbEvents = engine.usbEvents;
  out.audioRunning = engine.audioRunning;
  out.cpuAverage = engine.cpuAverage;
  out.cpuPeak = engine.cpuPeak;
  out.voices = engine.voices;
  out.underruns = engine.audioRunning ? audio().underruns() : 0;
  out.stackAudio = engine.stackAudio;
  out.stackUi = static_cast<int>(uxTaskGetStackHighWaterMark(nullptr));

  out.freeHeap = esp_get_free_heap_size();
  out.minFreeHeap = esp_get_minimum_free_heap_size();
  out.largestFreeBlock =
      static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT));
  std::snprintf(out.sd, sizeof(out.sd), "%s", sd_);

  const int64_t now = esp_timer_get_time();
  static ui::BatteryMonitor battery;
  static int64_t batteryAt = -kBatteryIntervalUs;
  if (now - batteryAt >= kBatteryIntervalUs) {
    battery.update(platform::batteryMillivolts(), out.usbMounted);
    batteryAt = now;
  }
  out.batteryMv = battery.millivolts();
  out.batteryPercent = battery.percent();
  out.batteryState = battery.state();
  const app::MotionStatus motion = app::motionStatus();
  out.motionPresent = motion.present;
  out.motionRoll = static_cast<int>(motion.rollDegrees);
  out.motionPitch = static_cast<int>(motion.pitchDegrees);
  out.motionShake = motion.shake;
  out.uptimeSeconds = static_cast<uint32_t>(now / 1000000);
}

void SistraSystem::levelMotion() { app::motionLevel(); }

void SistraSystem::changed() {
  dirty_ = true;
  changedAt_ = nowMs();
}

void SistraSystem::setVolume(uint8_t reg) {
  settings_.volume = reg;
  audio().setVolumeRegister(reg);
  changed();
}

void SistraSystem::setBrightness(uint8_t percent) {
  settings_.brightness = percent;
  applySettings();
  changed();
}

void SistraSystem::setWaitForKey(bool on) {
  settings_.waitForKey = on;
  changed();
}

void SistraSystem::applySettings() {
  display_.setBrightness(static_cast<uint8_t>(settings_.brightness * 255 / 100));
}

void SistraSystem::saveIfDue(uint32_t now) {
  if (!dirty_ || now - changedAt_ < kSaveDelayMs) return;
  dirty_ = false;
  saveSettings(settings_);
}

void SistraSystem::setSdStatus(const char* text) {
  // sdSelfTest's messages start with "SD: ", which the row label already says.
  if (std::strncmp(text, "SD: ", 4) == 0) text += 4;
  std::snprintf(sd_, sizeof(sd_), "%s", text);
}

void SistraSystem::runSdTest() {
  char message[32];
  platform::sdSelfTest(message, sizeof(message));
  setSdStatus(message);
}

void SistraSystem::panic() {
  sistra::PlayerCommand c;
  c.type = sistra::PlayerCommand::Panic;
  backend().send(c);
}

void SistraSystem::rebootToFlasher() {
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

}  // namespace sistra_fw
