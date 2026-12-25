#pragma once
#include <cstdint>

#include "ui/screen.h"
#include "ui/settings.h"
#include "ui/system_model.h"
#include "ui/theme.h"
#include "ui/version.h"
#include "ui/widgets.h"

namespace ui {

constexpr const char* kFirmwareVersion = kBayMudVersion;

// Shown while the board starts: the firmware's own animation, with status and any errors
// underneath. Each firmware subclasses it for its art and gives its own kAnimationMs: how
// long the animation runs, which the splash should stay up at least.
class SplashScreen : public Screen {
 public:
  static constexpr int kMaxMessages = 3;

  const char* title() const override { return ""; }
  void draw(Canvas& canvas, const Rect& body, App& app) final;

  // When the animation starts, in App::now() time. Before that the screen stays black.
  void setStart(uint32_t ms) { startMs_ = ms; }
  // Shows "Press any key" in place of the status and hint; the next key press dismisses
  // the splash.
  void setWaitForKey(bool wait) { waitForKey_ = wait; }
  bool waitingForKey() const { return waitForKey_; }
  void setStatus(const char* text);
  void setHint(const char* text);
  // Driver failures and the reason for the last restart. The oldest drops off when full.
  void addMessage(const char* text, uint8_t color = kWarn);
  int messageCount() const { return count_; }

 protected:
  // The art at `t` ms into the animation, on a black screen.
  virtual void drawArt(Canvas& canvas, float t) = 0;
  // Where the status line goes; the hint or prompt goes one line under it.
  virtual int textTop() const = 0;
  // "Press any key" pulses between these.
  virtual uint8_t promptColor(bool bright) const { return bright ? kMintLight : kMint; }

 private:
  // Returns the top of the message block.
  int drawMessages(Canvas& canvas, const Rect& body);

  char status_[40] = "";
  char hint_[40] = "";
  char messages_[kMaxMessages][40] = {};
  uint8_t colors_[kMaxMessages] = {};
  int count_ = 0;
  uint32_t startMs_ = 0;
  bool waitForKey_ = false;
};

// Bay Mud's: the red skull's lid cracks open, and the Bay Mud logo rises out and lands
// beside it.
class BayMudSplash : public SplashScreen {
 public:
  static constexpr uint32_t kAnimationMs = 1400;

 protected:
  void drawArt(Canvas& canvas, float t) override;
  int textTop() const override;
};

// Yes or no, over the screen that asked. No is selected first, so a stray Enter is safe.
// The owner hears of a yes through onConfirm() and a no through onDecline(); Back answers
// neither.
class ConfirmDialog : public Screen {
 public:
  const char* title() const override { return "Confirm"; }
  bool overlay() const override { return true; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

  void open(const char* question, Screen* owner, int id);

 private:
  void decline(App& app);

  char question_[40] = "";
  Screen* owner_ = nullptr;
  int id_ = 0;
  bool yes_ = false;
};

// Types a short text: a name, or with a longer limit a WiFi password. Every plain key types,
// Shift gives capitals and the symbols on the keycaps, Del rubs out, Enter confirms and `
// cancels.
class TextEntryDialog : public Screen {
 public:
  static constexpr int kDefaultLength = 16;
  static constexpr int kMaxLength = 63;

  const char* title() const override { return "Name"; }
  bool overlay() const override { return true; }
  bool playView() const override { return true; }  // so , . / ; type instead of moving
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

  // `maxLength` is how many characters can be typed, up to kMaxLength.
  void open(const char* prompt, const char* initial, Screen* owner, int id,
            int maxLength = kDefaultLength);

 private:
  char prompt_[32] = "";
  char text_[kMaxLength + 1] = "";
  int maxLength_ = kDefaultLength;
  Screen* owner_ = nullptr;
  int id_ = 0;
};

// Which firmware's manual Fn+h points to.
enum class Manual : uint8_t { BayMud, Workshop, Sistra, Clackputer };

// A QR code that opens the firmware's manual on the site, with its address beside it for
// typing in. Enter or Back closes it.
class ManualScreen : public Screen {
 public:
  explicit ManualScreen(Manual manual) : manual_(manual) {}
  const char* title() const override { return "Manual"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  Manual manual_;
};

// Restarts into the other firmware on the board, or says why it can't.
void switchFirmware(App& app);

// Picks the mode for the next start. Changing it restarts the board. When the board holds
// a second firmware, it's the last row, and choosing it restarts into that firmware.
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
    kStartupSound,
    kWaitForKey,
    kCcRate,
    kBattery,
    kMotion,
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

// The motion row's text: degrees from level, or "none" without an IMU.
void formatMotion(const SystemStatus& status, char* out, int size);

// The battery row's text and colour: percentage and volts, or why there isn't a percentage.
void formatBattery(const SystemStatus& status, char* out, int size, uint8_t& color);

}  // namespace ui
