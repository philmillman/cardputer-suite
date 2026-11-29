#pragma once
#include <cstdint>

#include "platform/display.h"
#include "sistra_store.h"
#include "ui/system_model.h"

namespace sistra_fw {

// The board behind the header and the System page. Sistra Cardputer is always a USB MIDI
// device, has no modes, and is the only firmware on its board.
class SistraSystem : public ui::SystemModel {
 public:
  SistraSystem(Settings& settings, platform::Display& display)
      : settings_(settings), display_(display) {}

  void status(ui::SystemStatus& out) const override;
  ui::Mode mode() const override { return ui::Mode::Sequencer; }

  uint8_t volume() const override { return settings_.volume; }
  void setVolume(uint8_t reg) override;
  uint8_t brightness() const override { return settings_.brightness; }
  void setBrightness(uint8_t percent) override;
  bool startupSound() const override { return false; }
  void setStartupSound(bool) override {}
  bool waitForKey() const override { return settings_.waitForKey; }
  void setWaitForKey(bool on) override;

  void requestUsbRole(ui::UsbRole) override {}
  void requestMode(ui::Mode) override {}
  void rebootToFlasher() override;
  void runSdTest() override;
  void panic() override;
  void levelMotion() override;

  void applySettings();
  // Saves a couple of seconds after the last change. Call from the UI loop.
  void saveIfDue(uint32_t nowMs);
  void setSdStatus(const char* text);

 private:
  void changed();

  Settings& settings_;
  platform::Display& display_;
  bool dirty_ = false;
  uint32_t changedAt_ = 0;
  char sd_[32] = "";
};

}  // namespace sistra_fw
