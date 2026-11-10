#include "ui/battery.h"

#include <cstdlib>

namespace ui {

int batteryPercent(int millivolts) {
  if (millivolts <= 0) return -1;
  // A LiPo's resting discharge curve: flat through the middle, steep at both ends.
  struct Point {
    int mv, percent;
  };
  constexpr Point kCurve[] = {{3300, 0},  {3500, 5},  {3600, 12}, {3700, 30},
                              {3800, 52}, {3900, 68}, {4000, 82}, {4100, 94}, {4150, 100}};
  constexpr int kPoints = static_cast<int>(sizeof(kCurve) / sizeof(kCurve[0]));
  if (millivolts <= kCurve[0].mv) return 0;
  for (int i = 1; i < kPoints; ++i) {
    if (millivolts < kCurve[i].mv) {
      const Point& a = kCurve[i - 1];
      const Point& b = kCurve[i];
      return a.percent + (millivolts - a.mv) * (b.percent - a.percent) / (b.mv - a.mv);
    }
  }
  return 100;
}

void BatteryMonitor::update(int millivolts, bool usbPowered) {
  usbPowered_ = usbPowered;
  if (millivolts <= 0) {
    smoothed_ = 0;
    pending_ = 0;
    return;
  }
  if (smoothed_ == 0) {
    smoothed_ = millivolts;
    return;
  }
  const int delta = millivolts - smoothed_;
  if (std::abs(delta) < kStepMv) {
    pending_ = 0;
    smoothed_ += delta / 4;
    return;
  }
  // Past the threshold: wait for another reading the same way before believing it, and
  // meanwhile leave the smoothed value alone.
  const int direction = delta > 0 ? 1 : -1;
  pending_ = (pending_ * direction > 0) ? pending_ + direction : direction;
  if (std::abs(pending_) < kStepReadings) return;
  pending_ = 0;
  stepCharging_ = direction > 0;
  smoothed_ = millivolts;
}

}  // namespace ui
