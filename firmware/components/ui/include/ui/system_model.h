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
  uint32_t bleEvents = 0;

  // Bluetooth MIDI.
  bool bluetoothOn = false;  // the setting, and so whether it started
  bool bleLinked = false;     // something has connected
  bool bleConnected = false;  // and is listening for MIDI
  uint32_t blePacketsIn = 0;
  uint32_t blePacketsOut = 0;
  uint32_t bleDropped = 0;
  int bleMtu = 0;

  bool audioRunning = false;
  int cpuAverage = 0;  // percent of the audio block's time budget
  int cpuPeak = 0;
  int voices = 0;
  uint32_t underruns = 0;

  uint32_t freeHeap = 0;
  uint32_t minFreeHeap = 0;
  int stackAudio = -1;  // least free stack seen, in bytes; -1 means no such task
  int stackSequencer = -1;
  int stackUi = -1;

  char sd[32] = "";       // e.g. "OK 29818MB" or "no card"
  char storage[32] = "";  // internal flash storage
  int batteryMv = 0;         // 0 when it can't be read
  int batteryPercent = -1;   // -1 when unknown
  BatteryState batteryState = BatteryState::Unknown;
  char lastKey[12] = "-";
  uint32_t uptimeSeconds = 0;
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

  virtual bool bluetooth() const = 0;
  // These save the choice and restart the board.
  virtual void requestBluetooth(bool on) = 0;
  virtual void requestUsbRole(UsbRole role) = 0;
  virtual void requestMode(Mode mode) = 0;
  virtual void rebootToFlasher() = 0;

  // The result shows up in SystemStatus::sd.
  virtual void runSdTest() = 0;
  virtual void panic() = 0;
};

}  // namespace ui
