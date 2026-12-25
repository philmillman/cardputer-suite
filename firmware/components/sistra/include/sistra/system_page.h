#pragma once
#include <cstdint>

#include "ui/screen.h"
#include "ui/screens.h"
#include "ui/version.h"
#include "ui/widgets.h"

namespace sistra {

// The word in the header's pill.
constexpr const char* kBadge = "SISTRA";
constexpr const char* kName = "Sistra Cardputer";
constexpr const char* kVersion = ui::kSistraVersion;

// How full the sample pool in flash is, for the System page.
struct PoolSummary {
  bool mounted = false;
  uint32_t usedBytes = 0;
  uint32_t capacityBytes = 0;
  int samples = 0;
};

class PoolInfo {
 public:
  virtual ~PoolInfo() = default;
  virtual PoolSummary poolSummary() const = 0;
};

// Volume, brightness, the SD card, the sample pool, battery, memory, and the way back to
// the ESP32's own flasher. Sistra Cardputer is the only firmware on its board, so there's
// no row for switching to another. Clackputer uses it too, with no pool and no SD card, and a
// row for who made its sounds.
class SystemPage : public ui::Screen {
 public:
  explicit SystemPage(const PoolInfo* pool = nullptr, const char* version = kVersion,
                      bool sdCard = true, const char* soundsBy = nullptr)
      : pool_(pool), version_(version), sdCard_(sdCard), soundsBy_(soundsBy) {}

  const char* title() const override { return "System"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

  void setPool(const PoolInfo* pool) { pool_ = pool; }

 private:
  enum Row {
    kVolume,
    kBrightness,
    kWaitForKey,
    kSdCard,
    kPool,
    kBattery,
    kMotion,
    kMemory,
    kDiagnostics,
    kFlasher,
    kVersionRow,
    kSoundsBy,
    kRowCount,
  };
  enum Confirm { kConfirmFlasher = 1 };

  int build(ui::App& app, ui::ListRow* rows, Row* ids);

  const PoolInfo* pool_;
  const char* version_;
  bool sdCard_;
  const char* soundsBy_;
  int selected_ = 0;
  int scroll_ = 0;
  ui::DiagnosticsScreen diagnostics_;
};

}  // namespace sistra
