#pragma once
#include <cstdio>
#include <cstring>

#include "ui/system_model.h"

// Stands in for the board in the desktop renderer and the UI tests. Requests that would
// restart the board are recorded instead.
class FakeSystem : public ui::SystemModel {
 public:
  FakeSystem() {
    s.usbMounted = true;
    s.usbEvents = 1423;
    s.audioRunning = true;
    s.cpuAverage = 24;
    s.cpuPeak = 46;
    s.voices = 3;
    s.freeHeap = 97 * 1024;
    s.minFreeHeap = 88 * 1024;
    s.stackAudio = 4812;
    s.stackSequencer = 3420;
    s.stackUi = 5120;
    std::snprintf(s.sd, sizeof(s.sd), "OK 29818MB");
    std::snprintf(s.storage, sizeof(s.storage), "12K of 1984K used");
    std::snprintf(s.lastKey, sizeof(s.lastKey), "2,5");
    s.uptimeSeconds = 754;
    s.batteryMv = 3980;
    s.batteryPercent = 78;
    s.batteryState = ui::BatteryState::OnBattery;
  }

  void useHost(bool attached, bool midi) {
    s.usbRole = ui::UsbRole::Host;
    s.usbMounted = false;
    s.hostAttached = attached;
    s.hostMidi = midi;
    if (attached) {
      s.vid = 0x16C0;
      s.pid = 0x0489;
      std::snprintf(s.product, sizeof(s.product), "%s", midi ? "minichord" : "");
      s.packetsIn = 812;
      s.packetsOut = 64;
    }
  }

  void status(ui::SystemStatus& out) const override { out = s; }
  ui::Mode mode() const override { return currentMode; }
  uint8_t volume() const override { return vol; }
  void setVolume(uint8_t reg) override { vol = reg; }
  uint8_t brightness() const override { return bright; }
  void setBrightness(uint8_t percent) override { bright = percent; }
  bool startupSound() const override { return sound; }
  void setStartupSound(bool on) override { sound = on; }
  bool waitForKey() const override { return waitKey; }
  void setWaitForKey(bool on) override { waitKey = on; }
  bool fastCc() const override { return ccFast; }
  void setFastCc(bool on) override { ccFast = on; }
  void requestUsbRole(ui::UsbRole role) override {
    requestedRole = static_cast<int>(role);
  }
  void requestMode(ui::Mode mode) override { requestedMode = static_cast<int>(mode); }
  void rebootToFlasher() override { flasherRequested = true; }
  const ui::OtherFirmware* otherFirmware() const override {
    return hasOther ? &other : nullptr;
  }
  bool switchFirmware() override {
    ++switchRequests;
    return switchWorks;
  }
  void runSdTest() override { ++sdTests; }
  void panic() override { ++panics; }

  ui::SystemStatus s;
  ui::Mode currentMode = ui::Mode::GuitarSynth;
  uint8_t vol = ui::kVolumeUnity;
  uint8_t bright = 50;
  bool sound = true;
  bool waitKey = true;
  bool ccFast = false;
  int requestedRole = -1;
  int requestedMode = -1;
  bool flasherRequested = false;
  // The other firmware on the board. Off, as on a board with only the one.
  bool hasOther = false;
  ui::OtherFirmware other{"Workshop Cardputer", "Writes Workshop Computer cards"};
  bool switchWorks = true;
  int switchRequests = 0;
  int sdTests = 0;
  int panics = 0;
};
