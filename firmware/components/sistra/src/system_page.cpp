#include "sistra/system_page.h"

#include <algorithm>
#include <cstdio>

#include "ui/app.h"
#include "ui/screens.h"
#include "ui/settings.h"
#include "ui/theme.h"

namespace sistra {
namespace {

int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

int directionOf(const ui::KeyAction& key) {
  if (key.action == ui::Action::Inc || key.action == ui::Action::Right) return 1;
  if (key.action == ui::Action::Dec || key.action == ui::Action::Left) return -1;
  return 0;
}

void copyText(char* out, size_t size, const char* text) {
  std::snprintf(out, size, "%s", text ? text : "");
}

}  // namespace

int SystemPage::build(ui::App& app, ui::ListRow* rows, Row* ids) {
  const ui::SystemStatus& s = app.status();
  ui::SystemModel& system = app.system();
  int n = 0;
  auto add = [&](Row id, const char* label) -> ui::ListRow& {
    rows[n] = ui::ListRow{};
    rows[n].label = label;
    ids[n] = id;
    return rows[n++];
  };

  ui::ListRow& volume = add(kVolume, "Volume");
  ui::formatVolume(system.volume(), volume.value, sizeof(volume.value));
  volume.bar = static_cast<float>(system.volume()) / 255.0f;

  ui::ListRow& brightness = add(kBrightness, "Brightness");
  std::snprintf(brightness.value, sizeof(brightness.value), "%d%%", system.brightness());
  brightness.bar = static_cast<float>(system.brightness()) / 100.0f;

  ui::ListRow& wait = add(kWaitForKey, "Press any key");
  copyText(wait.value, sizeof(wait.value), system.waitForKey() ? "On" : "Off");
  wait.valueColor = system.waitForKey() ? ui::kText : ui::kTextDim;

  if (sdCard_) {
    ui::ListRow& sd = add(kSdCard, "SD card");
    copyText(sd.value, sizeof(sd.value), s.sd[0] ? s.sd : "-");
    sd.opens = true;
  }

  if (pool_) {
    const PoolSummary p = pool_->poolSummary();
    ui::ListRow& pool = add(kPool, "Sample pool");
    pool.info = true;
    if (!p.mounted || p.capacityBytes == 0) {
      copyText(pool.value, sizeof(pool.value), "not found");
      pool.valueColor = ui::kBad;
    } else {
      // Seconds at 32kHz, which is how much sound it holds.
      const uint32_t usedS = p.usedBytes / 64000;
      const uint32_t totalS = p.capacityBytes / 64000;
      std::snprintf(pool.value, sizeof(pool.value), "%d  %lus of %lus", p.samples,
                    static_cast<unsigned long>(usedS), static_cast<unsigned long>(totalS));
      pool.bar = static_cast<float>(p.usedBytes) / static_cast<float>(p.capacityBytes);
    }
  }

  ui::ListRow& battery = add(kBattery, "Battery");
  battery.info = true;
  ui::formatBattery(s, battery.value, sizeof(battery.value), battery.valueColor);

  ui::ListRow& motion = add(kMotion, "Motion");
  ui::formatMotion(s, motion.value, sizeof(motion.value));
  motion.valueColor = s.motionPresent ? ui::kText : ui::kTextDim;
  if (s.motionPresent) {
    motion.opens = true;  // Enter levels it
  } else {
    motion.info = true;
  }

  ui::ListRow& memory = add(kMemory, "Memory");
  memory.info = true;
  std::snprintf(memory.value, sizeof(memory.value), "%luK free  min %luK",
                static_cast<unsigned long>(s.freeHeap / 1024),
                static_cast<unsigned long>(s.minFreeHeap / 1024));

  ui::ListRow& diagnostics = add(kDiagnostics, "Diagnostics");
  diagnostics.opens = true;
  if (s.audioRunning) {
    std::snprintf(diagnostics.value, sizeof(diagnostics.value), "CPU %d%%", s.cpuPeak);
  }

  ui::ListRow& flasher = add(kFlasher, "Flash mode");
  copyText(flasher.value, sizeof(flasher.value), "restart");
  flasher.valueColor = ui::kTextDim;
  flasher.opens = true;

  ui::ListRow& version = add(kVersionRow, "Firmware");
  copyText(version.value, sizeof(version.value), version_);
  version.valueColor = ui::kTextDim;
  version.info = true;

  if (soundsBy_) {
    ui::ListRow& sounds = add(kSoundsBy, "Sounds by");
    copyText(sounds.value, sizeof(sounds.value), soundsBy_);
    sounds.info = true;
  }
  return n;
}

bool SystemPage::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  Row ids[kRowCount];
  const int n = build(app, rows, ids);
  if (ui::moveSelection(key, rows, n, selected_)) return true;
  selected_ = clampInt(selected_, 0, n - 1);
  const Row row = ids[selected_];
  ui::SystemModel& system = app.system();
  const int direction = directionOf(key);
  if (direction != 0) {
    if (row == kVolume) {
      const int step = key.big ? 12 : 2;  // 6dB or 1dB
      system.setVolume(static_cast<uint8_t>(clampInt(system.volume() + direction * step, 0, 255)));
    } else if (row == kBrightness) {
      const int step = key.big ? 25 : 5;
      system.setBrightness(static_cast<uint8_t>(
          clampInt(system.brightness() + direction * step, ui::kMinBrightness, 100)));
    } else if (row == kWaitForKey) {
      system.setWaitForKey(!system.waitForKey());
    }
    return true;
  }
  if (key.action != ui::Action::Enter) return false;
  if (row == kWaitForKey) {
    system.setWaitForKey(!system.waitForKey());
  } else if (row == kSdCard) {
    system.runSdTest();
    app.toast("Testing SD card");
  } else if (row == kMotion) {
    if (!app.status().motionPresent) return false;
    system.levelMotion();
    app.toast("Level now");
  } else if (row == kDiagnostics) {
    app.push(&diagnostics_);
  } else if (row == kFlasher) {
    app.confirm("Restart into the flasher?", this, kConfirmFlasher);
  }
  return true;
}

void SystemPage::onConfirm(int id, ui::App& app) {
  if (id == kConfirmFlasher) app.system().rebootToFlasher();
}

void SystemPage::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  ui::ListRow rows[kRowCount];
  Row ids[kRowCount];
  const int n = build(app, rows, ids);
  selected_ = clampInt(selected_, 0, n - 1);
  ui::drawList(canvas, body.inset(2), rows, n, selected_, scroll_);
}

}  // namespace sistra
