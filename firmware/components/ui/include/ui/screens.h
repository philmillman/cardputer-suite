#pragma once
#include <cstdint>

#include "ui/screen.h"
#include "ui/settings.h"
#include "ui/system_model.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace ui {

constexpr const char* kFirmwareVersion = "0.1.0-dev";

// Shown while the board starts. A placeholder: the branded design replaces draw() later,
// and nothing else needs to change.
class SplashScreen : public Screen {
 public:
  static constexpr int kMaxMessages = 3;

  const char* title() const override { return ""; }
  void draw(Canvas& canvas, const Rect& body, App& app) override;

  void setStatus(const char* text);
  void setHint(const char* text);
  // Driver failures and the reason for the last restart. The oldest drops off when full.
  void addMessage(const char* text, uint8_t color = kWarn);
  int messageCount() const { return count_; }

 private:
  char status_[40] = "";
  char hint_[40] = "";
  char messages_[kMaxMessages][40] = {};
  uint8_t colors_[kMaxMessages] = {};
  int count_ = 0;
};

// Yes or no, over the screen that asked. No is selected first, so a stray Enter is safe.
class ConfirmDialog : public Screen {
 public:
  const char* title() const override { return "Confirm"; }
  bool overlay() const override { return true; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

  void open(const char* question, Screen* owner, int id);

 private:
  char question_[40] = "";
  Screen* owner_ = nullptr;
  int id_ = 0;
  bool yes_ = false;
};

// Types a short name. Every plain key types, Shift gives capitals, Del rubs out, Enter
// confirms and ` cancels.
class TextEntryDialog : public Screen {
 public:
  static constexpr int kMaxLength = 16;

  const char* title() const override { return "Name"; }
  bool overlay() const override { return true; }
  bool playView() const override { return true; }  // so , . / ; type instead of moving
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

  void open(const char* prompt, const char* initial, Screen* owner, int id);

 private:
  char prompt_[32] = "";
  char text_[kMaxLength + 1] = "";
  Screen* owner_ = nullptr;
  int id_ = 0;
};

// Picks the mode for the next start. Changing it restarts the board.
class ModeMenuScreen : public Screen {
 public:
  const char* title() const override { return "Modes"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;

  void reset(Mode current) { selected_ = static_cast<int>(current); }

 private:
  int selected_ = 0;
};

// Stands in for a mode's pages until they're written.
class PlaceholderScreen : public Screen {
 public:
  PlaceholderScreen(const char* title, const char* heading, const char* detail)
      : title_(title), heading_(heading), detail_(detail) {}
  const char* title() const override { return title_; }
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  const char* title_;
  const char* heading_;
  const char* detail_;
};

// The bring-up status page's numbers, kept for checking the board.
class DiagnosticsScreen : public Screen {
 public:
  const char* title() const override { return "Diagnostics"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  static constexpr int kRows = 11;
  int build(App& app, ListRow* rows);
  int selected_ = 0;
  int scroll_ = 0;
};

// USB role, volume, brightness, SD card, flasher. One of these is the last page of every
// mode.
class SystemScreen : public Screen {
 public:
  const char* title() const override { return "System"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;

 private:
  enum Row {
    kUsbRole,
    kUsbState,
    kUsbTraffic,
    kVolume,
    kBrightness,
    kSdCard,
    kStorage,
    kDiagnostics,
    kFlasher,
    kVersion,
    kRowCount,
  };
  enum Confirm { kConfirmRole = 1, kConfirmFlasher };

  void build(App& app, ListRow* rows);
  void change(App& app, int direction, bool big);

  int selected_ = kUsbRole;
  int scroll_ = 0;
  DiagnosticsScreen diagnostics_;
};

// Formats the codec volume register as decibels, or "mute".
void formatVolume(uint8_t reg, char* out, int size);

}  // namespace ui
