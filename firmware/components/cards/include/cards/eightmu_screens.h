#pragma once
#include <cstdint>

#include "cards/eightmu.h"
#include "cards/eightmu_model.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace cards {

// One control's USB and TRS channel and CC, with numeric fields edited by Enter or the
// arrows. Pushed from ControlsScreen.
class ControlScreen : public ui::Screen {
 public:
  void begin(eightmu::Config* config, int index);

  const char* title() const override { return title_; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void onText(int id, const char* text, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  enum Row { kUsbChannel, kUsbCc, kTrsChannel, kTrsCc, kRowCount };
  void adjust(int row, int direction, bool big);

  eightmu::Config* config_ = nullptr;
  int index_ = 0;
  char title_[20] = "";
  int selected_ = 0;
  int scroll_ = 0;
};

// The 16 analogue controls: eight faders and eight motion axes.
class ControlsScreen : public ui::Screen {
 public:
  void begin(eightmu::Config* config);

  const char* title() const override { return "Controls"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  eightmu::Config* config_ = nullptr;
  int selected_ = 0;
  int scroll_ = 0;
  ControlScreen edit_;
};

// One button's channel, mode and two values, for USB and TRS. Pushed from ButtonsScreen.
class ButtonScreen : public ui::Screen {
 public:
  void begin(eightmu::Config* config, int index);

  const char* title() const override { return title_; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void onText(int id, const char* text, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  enum Row {
    kUsbChannel,
    kUsbMode,
    kUsbParamA,
    kUsbParamB,
    kTrsChannel,
    kTrsMode,
    kTrsParamA,
    kTrsParamB,
    kRowCount,
  };
  void adjust(int row, int direction, bool big);

  eightmu::Config* config_ = nullptr;
  int index_ = 0;
  char title_[14] = "";
  int selected_ = 0;
  int scroll_ = 0;
};

// The four buttons, each opening ButtonScreen.
class ButtonsScreen : public ui::Screen {
 public:
  void begin(eightmu::Config* config);

  const char* title() const override { return "Buttons"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  eightmu::Config* config_ = nullptr;
  int selected_ = 0;
  int scroll_ = 0;
  ButtonScreen edit_;
};

// The device options that apply across all banks.
class EightMuOptionsScreen : public ui::Screen {
 public:
  void begin(eightmu::Config* config) {
    config_ = config;
    selected_ = 0;
    scroll_ = 0;
  }
  const char* title() const override { return "8mu options"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  enum Row { kLedFlash, kRotate, kMidiThru, kTrsType, kRowCount };
  eightmu::Config* config_ = nullptr;
  int selected_ = 0;
  int scroll_ = 0;
};

// What the 8mu sends over USB, for checking a mapping while you set it up.
class EightMuMonitorScreen : public ui::Screen {
 public:
  explicit EightMuMonitorScreen(EightMuModel& model) : model_(model) {}

  const char* title() const override { return "8mu monitor"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  EightMuModel& model_;
  int selected_ = 0;
  int scroll_ = 0;
};

// The 8mu page. The main list has the bank, the device status, the three groups of
// settings, writing the change and reading it back.
class EightMuScreen : public ui::Screen {
 public:
  explicit EightMuScreen(EightMuModel& model) : model_(model), monitor_(model) {}

  const char* title() const override { return "8mu"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

 private:
  enum Row {
    kBank,
    kStatus,
    kControls,
    kButtons,
    kOptions,
    kMonitor,
    kSaveAll,
    kLoadAll,
    kWrite,
    kReload,
    kRowCount,
  };
  enum class Pending : uint8_t { None, Bank, Reload, Write };
  enum Confirm {
    kConfirmWrite = 1,
    kConfirmReload,
    kConfirmBank,
    kConfirmSaveAll,
    kConfirmLoadAll,
  };

  bool dirty() const;
  bool ready() const;
  void copyFrom(const eightmu::Config& config);
  void buildRows(ui::ListRow* rows, Row* ids);
  void beginReload(ui::App& app, bool discard);
  void beginWrite(ui::App& app);
  void sendWrite(ui::App& app);
  void beginBankChange(int bank, ui::App& app);
  void sendBankChange(int bank, ui::App& app);

  EightMuModel& model_;
  eightmu::Config editing_;
  eightmu::Config saved_;
  eightmu::Config expected_;
  bool loaded_ = false;
  bool remoteBankChanged_ = false;
  uint32_t generation_ = 0;
  EightMuModel::BackupState lastBackupState_ = EightMuModel::BackupState::Idle;
  Pending pending_ = Pending::None;
  int pendingBank_ = -1;
  uint32_t pendingAt_ = 0;
  bool pendingRequested_ = false;

  int selected_ = 0;
  int scroll_ = 0;
  ControlsScreen controls_;
  ButtonsScreen buttons_;
  EightMuOptionsScreen options_;
  EightMuMonitorScreen monitor_;
};

}  // namespace cards
