#pragma once
#include <cstdint>

#include "ui/canvas.h"
#include "ui/keys.h"
#include "ui/screen.h"
#include "ui/screens.h"
#include "ui/system_model.h"

namespace ui {

// What a firmware built on the App can switch off. The defaults are the Bay Mud app's.
struct AppOptions {
  // The word in the header's pill. Null shows the mode's short name.
  const char* badge = nullptr;
  // Fn+` opens the mode menu. Without modes it offers to restart into the other firmware,
  // when the board has one.
  bool modes = true;
  // Fn+x sends all notes off.
  bool panic = true;
  // Fn+h shows a QR code for this manual.
  Manual manual = Manual::BayMud;
  // Fn+1-9 go to the page as keys with `fn` set, instead of jumping between pages.
  bool fnDigits = false;
};

// Holds a mode's pages and the screens pushed on top of them, routes keys, and draws
// the header. Tab and Fn+1-9 move between pages; Back leaves a pushed screen. Fn+h shows
// the manual's QR code.
class App {
 public:
  static constexpr int kMaxPages = 9;
  static constexpr int kMaxStack = 6;

  explicit App(SystemModel& system, const AppOptions& options = {});

  SystemModel& system() { return system_; }
  const SystemStatus& status() const { return status_; }
  uint32_t now() const { return nowMs_; }

  void addPage(Screen* page);
  int pageCount() const { return pageCount_; }
  int page() const { return page_; }
  void setPage(int index);

  void push(Screen* screen);
  void pop();
  Screen* top();
  int stackDepth() const { return stackDepth_; }

  // A splash takes the whole screen, and keys are ignored until it's dismissed, except
  // that one waiting for a key is dismissed by the next press.
  void showSplash(SplashScreen* splash) { splash_ = splash; }
  void dismissSplash() { splash_ = nullptr; }
  bool splashShowing() const { return splash_ != nullptr; }

  // On yes, calls owner->onConfirm(id).
  void confirm(const char* question, Screen* owner, int id);
  // On Enter, calls owner->onText(id, text).
  // At most `maxLength` characters can be typed.
  void editText(const char* prompt, const char* initial, Screen* owner, int id,
                int maxLength = TextEntryDialog::kDefaultLength);
  // The mode menu, or with no modes, the question whether to restart into the other
  // firmware.
  void openModeMenu();
  void toast(const char* text, uint32_t durationMs = 1500);

  void handleKey(const RawKey& key);
  void tick(uint32_t nowMs);
  void draw(Canvas& canvas);

 private:
  enum OwnConfirm { kConfirmFlasher = 1, kConfirmSwitch };
  class Self : public Screen {
   public:
    const char* title() const override { return ""; }
    void draw(Canvas&, const Rect&, App&) override {}
    void onConfirm(int id, App& app) override;
  };

  void drawHeader(Canvas& canvas, Screen* titled);
  void noticeTopChange();
  void handleKeyInner(const RawKey& key);
  void refreshStatus();

  SystemModel& system_;
  AppOptions options_;
  SystemStatus status_;
  Screen* pages_[kMaxPages] = {};
  int pageCount_ = 0;
  int page_ = 0;
  Screen* stack_[kMaxStack] = {};
  int stackDepth_ = 0;
  SplashScreen* splash_ = nullptr;
  // The key that dismissed the splash, whose release mustn't reach the screen under it.
  char swallowRelease_ = 0;

  ConfirmDialog dialog_;
  TextEntryDialog textEntry_;
  Screen* shown_ = nullptr;
  ModeMenuScreen modeMenu_;
  ManualScreen manual_;
  Self self_;

  char toast_[40] = "";
  uint32_t toastUntil_ = 0;
  uint32_t nowMs_ = 0;
  uint32_t lastStatusMs_ = 0;
  bool statusRead_ = false;
};

}  // namespace ui
