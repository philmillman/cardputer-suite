#pragma once
#include <cstdint>

#include "cards_store.h"
#include "platform/display.h"
#include "ui/system_model.h"

namespace wscards {

// The board behind the header and the System page. Workshop Cardputer has no sound and
// no modes, so those parts of the model do nothing.
class CardsSystem : public ui::SystemModel {
 public:
  CardsSystem(Settings& settings, platform::Display& display)
      : settings_(settings), display_(display) {}

  void status(ui::SystemStatus& out) const override;
  ui::Mode mode() const override { return ui::Mode::GuitarSynth; }

  uint8_t volume() const override { return 0; }
  void setVolume(uint8_t) override {}
  uint8_t brightness() const override { return settings_.brightness; }
  void setBrightness(uint8_t percent) override;
  bool startupSound() const override { return false; }
  void setStartupSound(bool) override {}
  bool waitForKey() const override { return settings_.waitForKey; }
  void setWaitForKey(bool on) override;

  void requestUsbRole(ui::UsbRole) override {}
  void requestMode(ui::Mode) override {}
  void rebootToFlasher() override;
  const ui::OtherFirmware* otherFirmware() const override;
  bool switchFirmware() override;
  void runSdTest() override;
  void panic() override {}

  void applySettings();
  // Saves a couple of seconds after the last change. Call from the UI loop.
  void saveIfDue(uint32_t nowMs);
  void setSdStatus(const char* text);
  // The worker task, for its spare stack, which goes in the status where the Bay Mud app
  // puts its sequencer task's.
  void setWorker(const class Worker* worker) { worker_ = worker; }
  // The 8mu watcher, for the System page's 8mu row.
  void setEightMu(const class EightMu* eightMu) { eightMu_ = eightMu; }

 private:
  const class Worker* worker_ = nullptr;
  const class EightMu* eightMu_ = nullptr;
  Settings& settings_;
  platform::Display& display_;
  bool dirty_ = false;
  uint32_t changedAt_ = 0;
  char sd_[32] = "";
};

}  // namespace wscards
