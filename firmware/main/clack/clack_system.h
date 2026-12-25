#pragma once
#include <cstdint>

#include "clack_store.h"
#include "platform/display.h"
#include "ui/system_model.h"

namespace clack_fw {

// The board behind the header and the System page. Clackputer is always a USB MIDI device,
// has no modes, and is the only firmware on its board.
class ClackSystem : public ui::SystemModel {
 public:
  ClackSystem(Settings& settings, platform::Display& display)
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
  void runSdTest() override {}
  void panic() override;
  void levelMotion() override;

  void applySettings();
  // Saves a couple of seconds after the last change, once the music has stopped, since
  // writing flash holds the sound up. Call from the UI loop.
  void saveIfDue(uint32_t nowMs, bool playing);

 private:
  void changed();

  Settings& settings_;
  platform::Display& display_;
  bool dirty_ = false;
  uint32_t changedAt_ = 0;
};

}  // namespace clack_fw
