#pragma once
#include <cstdint>

#include "ui/battery.h"
#include "ui/settings.h"

namespace ui {

// A snapshot of the board's state, for the header, System and Diagnostics screens.
struct SystemStatus {
  UsbRole usbRole = UsbRole::Device;
  bool usbMounted = false;  // device mode: a host has set us up

  // Host mode.
  bool hostAttached = false;
  bool hostMidi = false;
  uint16_t vid = 0;
  uint16_t pid = 0;
  char product[24] = "";
  uint32_t packetsIn = 0;
  uint32_t packetsOut = 0;
  uint32_t hostErrors = 0;

  uint32_t usbEvents = 0;
  uint32_t dinEvents = 0;

  bool audioRunning = false;
  int cpuAverage = 0;  // percent of the audio block's time budget
  int cpuPeak = 0;
  int voices = 0;
  uint32_t underruns = 0;

  uint32_t freeHeap = 0;
  uint32_t minFreeHeap = 0;
  uint32_t largestFreeBlock = 0;  // 0 when the board doesn't report it
  int stackAudio = -1;  // least free stack seen, in bytes; -1 means no such task
  int stackSequencer = -1;
  int stackUi = -1;

  char sd[32] = "";       // e.g. "OK 29818MB" or "no card"
  char storage[32] = "";  // internal flash storage
  // A short device-specific line for the System page, e.g. an 8mu's state. Empty hides
  // the row.
  char accessory[28] = "";
  int batteryMv = 0;         // 0 when it can't be read
  int batteryPercent = -1;   // -1 when unknown
  BatteryState batteryState = BatteryState::Unknown;
  // The IMU: degrees from level, and how hard it's being shaken (0..1).
  bool motionPresent = false;
  int motionRoll = 0;
  int motionPitch = 0;
  float motionShake = 0.0f;
  char lastKey[12] = "-";
  uint32_t uptimeSeconds = 0;
};

// The other firmware on the board, in the other app slot. The mode menu offers to restart
// into it.
struct OtherFirmware {
  const char* name;         // "Workshop Cardputer"
  const char* description;  // one short line, as a mode's
};

// What the UI can ask of the board. The firmware implements it; the desktop renderer
// and tests use a fake.
class SystemModel {
 public:
  virtual ~SystemModel() = default;

  virtual void status(SystemStatus& out) const = 0;
  virtual Mode mode() const = 0;

  virtual uint8_t volume() const = 0;
  virtual void setVolume(uint8_t reg) = 0;
  virtual uint8_t brightness() const = 0;
  virtual void setBrightness(uint8_t percent) = 0;
  virtual bool startupSound() const = 0;
  virtual void setStartupSound(bool on) = 0;
  virtual bool waitForKey() const = 0;
  virtual void setWaitForKey(bool on) = 0;
  // Whether the Sequencer's and LFO mode's modulators send CCs at twice the rate.
  virtual bool fastCc() const { return false; }
  virtual void setFastCc(bool on) { (void)on; }

  // These save the choice and restart the board.
  virtual void requestUsbRole(UsbRole role) = 0;
  virtual void requestMode(Mode mode) = 0;
  virtual void rebootToFlasher() = 0;

  // Null when the board holds only this firmware.
  virtual const OtherFirmware* otherFirmware() const { return nullptr; }
  // Restarts into the other firmware. Returns false, having changed nothing, when its
  // image can't be started.
  virtual bool switchFirmware() { return false; }

  // Takes the way the board is held now as level, for the motion sources.
  virtual void levelMotion() {}

  // The result shows up in SystemStatus::sd.
  virtual void runSdTest() = 0;
  virtual void panic() = 0;
};

}  // namespace ui
