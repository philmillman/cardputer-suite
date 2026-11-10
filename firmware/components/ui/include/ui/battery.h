#pragma once
#include <cstdint>

namespace ui {

// A LiPo cell's charge from its voltage, 0..100, or -1 if the reading is missing.
int batteryPercent(int millivolts);

// What the battery reading means.
enum class BatteryState : uint8_t {
  Unknown,      // no reading
  OnBattery,    // running from the battery: the percentage is real
  Charging,     // the switch is on and a charger or computer is plugged in
  SwitchedOff,  // running from USB with the battery switched off, so not charging
};

// Smooths the battery reading and works out which state it's in.
//
// The Cardputer-ADV has no charge-status line, only a voltage on GPIO10, so the state is
// inferred:
// - Switched off: the side switch disconnects the battery, and USB then powers the board
//   through a diode, so GPIO10 reads USB's 5V less that diode. A LiPo cell never goes over
//   about 4.2V, so a reading over kSwitchedOffMv can only mean this. It doesn't charge in
//   this state either.
// - Charging, from USB: a computer has set the board up as a USB device, so it's on USB
//   power.
// - Charging, from a step in the voltage: plugging in a charger lifts the battery's voltage
//   by tens of millivolts at once, as current starts flowing into it, and unplugging drops
//   it again. Two readings in a row past the threshold count, so a single noisy one
//   doesn't. Turning the switch on while plugged in drops the reading from the USB level
//   to the battery's, and that counts as charging too.
// A charger already plugged in at power-on, with the switch on, other than a computer,
// isn't noticed until it's unplugged and plugged in again.
class BatteryMonitor {
 public:
  static constexpr int kStepMv = 35;
  static constexpr int kStepReadings = 2;
  static constexpr int kSwitchedOffMv = 4300;

  // Call about once a second. `millivolts` is 0 when there's no reading.
  void update(int millivolts, bool usbPowered);

  BatteryState state() const;
  int millivolts() const { return smoothed_; }
  // From the voltage. It's only the battery's charge in the OnBattery state: charging lifts
  // the voltage, and switched off it isn't the battery's at all.
  int percent() const { return batteryPercent(smoothed_); }
  bool charging() const { return state() == BatteryState::Charging; }

 private:
  int smoothed_ = 0;
  int pending_ = 0;  // readings in a row past a threshold, signed by direction
  bool stepCharging_ = false;
  bool switchedOff_ = false;
  bool usbPowered_ = false;
};

}  // namespace ui
