#pragma once
#include <cstdint>

namespace ui {

// A LiPo cell's charge from its voltage, 0..100, or -1 if the reading is missing.
int batteryPercent(int millivolts);

// Smooths the battery reading and works out whether it's charging.
//
// The Cardputer-ADV has no charge-status line, only the battery voltage, so charging is
// inferred two ways:
// - USB power: a computer has set the board up as a USB device, so it's on USB power.
// - A step in the voltage: plugging in a charger lifts the battery's voltage by tens of
//   millivolts at once, as current starts flowing into it, and unplugging drops it again.
//   Two readings in a row past the threshold count, so a single noisy one doesn't.
// A charger already plugged in at power-on, other than a computer, isn't noticed until
// it's unplugged and plugged in again.
class BatteryMonitor {
 public:
  static constexpr int kStepMv = 35;
  static constexpr int kStepReadings = 2;

  // Call about once a second. `millivolts` is 0 when there's no reading.
  void update(int millivolts, bool usbPowered);

  int millivolts() const { return smoothed_; }
  // From the voltage. While charging it reads high, so the UI doesn't show it then.
  int percent() const { return batteryPercent(smoothed_); }
  bool charging() const { return usbPowered_ || stepCharging_; }

 private:
  int smoothed_ = 0;
  int pending_ = 0;  // readings in a row past the step threshold, signed by direction
  bool stepCharging_ = false;
  bool usbPowered_ = false;
};

}  // namespace ui
