#pragma once
#include <cstdint>

#include "platform/display.h"
#include "ui/settings.h"
#include "ui/system_model.h"

namespace app {

// The real board behind the UI's System and Diagnostics pages.
class BoardSystem : public ui::SystemModel {
 public:
  BoardSystem(ui::Settings& settings, platform::Display& display)
      : settings_(settings), display_(display) {}

  void status(ui::SystemStatus& out) const override;
  ui::Mode mode() const override { return settings_.mode; }

  uint8_t volume() const override { return settings_.volume; }
  void setVolume(uint8_t reg) override;
  uint8_t brightness() const override { return settings_.brightness; }
  void setBrightness(uint8_t percent) override;
  bool startupSound() const override { return settings_.startupSound; }
  void setStartupSound(bool on) override {
    settings_.startupSound = on;
    changed();
  }
  bool waitForKey() const override { return settings_.waitForKey; }
  void setWaitForKey(bool on) override {
    settings_.waitForKey = on;
    changed();
  }
  bool fastCc() const override { return settings_.fastCc; }
  void setFastCc(bool on) override;

  void requestUsbRole(ui::UsbRole role) override;
  void requestMode(ui::Mode mode) override;
  void rebootToFlasher() override;
  const ui::OtherFirmware* otherFirmware() const override;
  bool switchFirmware() override;
  void runSdTest() override;
  void panic() override;
  void levelMotion() override;

  // Applies the volume and brightness settings to the hardware.
  void applySettings();
  // Saves settings a couple of seconds after the last change, so holding a key doesn't
  // write flash on every step. Call from the UI loop.
  void saveIfDue(uint32_t nowMs);
  void setLastKey(uint8_t row, uint8_t col);
  void setSdStatus(const char* text);

 private:
  void changed();
  [[noreturn]] void restart(const char* message);

  ui::Settings& settings_;
  platform::Display& display_;
  bool dirty_ = false;
  uint32_t changedAt_ = 0;
  char lastKey_[12] = "-";
  char sd_[32] = "";
};

}  // namespace app
