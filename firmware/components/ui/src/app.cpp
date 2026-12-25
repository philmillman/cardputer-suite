#include "ui/app.h"

#include <cstdio>
#include <cstring>

#include "ui/theme.h"
#include "ui/widgets.h"

namespace ui {
namespace {

constexpr uint32_t kStatusIntervalMs = 100;

}  // namespace

App::App(SystemModel& system, const AppOptions& options)
    : system_(system), options_(options), manual_(options.manual) {}

void App::addPage(Screen* page) {
  if (pageCount_ < kMaxPages) pages_[pageCount_++] = page;
}

void App::setPage(int index) {
  if (index < 0 || index >= pageCount_) return;
  stackDepth_ = 0;
  page_ = index;
}

void App::push(Screen* screen) {
  if (stackDepth_ < kMaxStack) stack_[stackDepth_++] = screen;
}

void App::pop() {
  if (stackDepth_ > 0) --stackDepth_;
}

Screen* App::top() {
  if (stackDepth_ > 0) return stack_[stackDepth_ - 1];
  return pageCount_ > 0 ? pages_[page_] : nullptr;
}

void App::confirm(const char* question, Screen* owner, int id) {
  dialog_.open(question, owner ? owner : &self_, id);
  push(&dialog_);
}

void App::editText(const char* prompt, const char* initial, Screen* owner, int id,
                   int maxLength) {
  textEntry_.open(prompt, initial, owner, id, maxLength);
  push(&textEntry_);
}

void App::noticeTopChange() {
  Screen* now = top();
  if (now == shown_) return;
  Screen* before = shown_;
  shown_ = now;
  // A dialog over a play view doesn't hide it for long, but the notes still need letting go.
  if (before) before->onHide(*this);
}

void App::openModeMenu() {
  if (!options_.modes) {
    // No modes of its own, so all there is to offer is the other firmware.
    const OtherFirmware* other = system_.otherFirmware();
    if (!other || top() == &dialog_) return;
    char question[40];
    std::snprintf(question, sizeof(question), "Restart into %s?", other->name);
    confirm(question, &self_, kConfirmSwitch);
    return;
  }
  if (top() == &modeMenu_) return;
  modeMenu_.reset(system_.mode());
  push(&modeMenu_);
}

void App::toast(const char* text, uint32_t durationMs) {
  std::snprintf(toast_, sizeof(toast_), "%s", text);
  toastUntil_ = nowMs_ + durationMs;
}

void App::Self::onConfirm(int id, App& app) {
  if (id == kConfirmFlasher) app.system().rebootToFlasher();
  if (id == kConfirmSwitch) switchFirmware(app);
}

void App::handleKey(const RawKey& raw) {
  handleKeyInner(raw);
  noticeTopChange();
}

void App::handleKeyInner(const RawKey& raw) {
  if (splash_) {
    if (raw.pressed && splash_->waitingForKey()) {
      dismissSplash();
      swallowRelease_ = raw.key;
    }
    return;
  }
  if (!raw.pressed && swallowRelease_ && raw.key == swallowRelease_) {
    swallowRelease_ = 0;
    return;
  }
  Screen* screen = top();
  if (!screen) return;
  KeyAction key = mapKey(raw, screen->playView());
  if (key.action == Action::Page && options_.fnDigits) key.action = Action::Char;
  if (key.action == Action::None) return;

  if (key.action == Action::Panic) {
    if (!options_.panic) return;
    system_.panic();
    toast("Panic: all notes off");
    return;
  }
  if (screen->overlay() || screen->holdsKeys()) {
    screen->onKey(key, *this);
    return;
  }
  switch (key.action) {
    case Action::ModeMenu:
      openModeMenu();
      return;
    case Action::Flasher:
      confirm("Restart into the flasher?", &self_, kConfirmFlasher);
      return;
    case Action::Manual:
      if (top() != &manual_) push(&manual_);
      return;
    case Action::Page:
      setPage(key.page);
      return;
    case Action::NextPage:
      if (pageCount_ > 0) setPage((page_ + 1) % pageCount_);
      return;
    case Action::PrevPage:
      if (pageCount_ > 0) setPage((page_ + pageCount_ - 1) % pageCount_);
      return;
    default:
      break;
  }
  const bool used = screen->onKey(key, *this);
  if (!used && key.action == Action::Back) pop();
}

void App::refreshStatus() {
  system_.status(status_);
  lastStatusMs_ = nowMs_;
  statusRead_ = true;
}

void App::tick(uint32_t nowMs) {
  nowMs_ = nowMs;
  noticeTopChange();
  if (!statusRead_ || nowMs_ - lastStatusMs_ >= kStatusIntervalMs) refreshStatus();
  if (splash_) {
    splash_->tick(nowMs, *this);
  } else if (Screen* screen = top()) {
    screen->tick(nowMs, *this);
  }
}

void App::drawHeader(Canvas& canvas, Screen* titled) {
  canvas.fillRect(0, 0, Canvas::kWidth, kHeaderHeight - 1, kPanel);
  canvas.hline(0, kHeaderHeight - 1, Canvas::kWidth, kLine);

  const char* mode = options_.badge ? options_.badge : modeShortName(system_.mode());
  const int pillW = Canvas::textWidth(mode, Font::Small) + 8;
  canvas.fillRect(kMargin, 2, pillW, kHeaderHeight - 5, kAccent);
  canvas.text({kMargin, 2, pillW, kHeaderHeight - 5}, mode, kBlack, Font::Small, Align::Center);

  // The battery at the right edge, then the USB state.
  int right = Canvas::kWidth - kMargin;
  if (status_.batteryState != BatteryState::Unknown) {
    right -= drawBattery(canvas, right, (kHeaderHeight - 1) / 2, status_.batteryPercent,
                         status_.batteryState) +
             6;
  }
  const char* usb = "USB";
  uint8_t usbColor = kTextDim;
  if (status_.usbRole == UsbRole::Host) {
    usb = "HOST";
    if (status_.hostMidi) {
      usbColor = kGood;
    } else if (status_.hostAttached) {
      usbColor = kWarn;
    }
  } else if (status_.usbMounted) {
    usbColor = kGood;
  }
  const int usbW = Canvas::textWidth(usb, Font::Small);
  canvas.text({right - usbW, 0, usbW, kHeaderHeight - 1}, usb, usbColor, Font::Small,
              Align::Right);
  right -= usbW + 8;

  // One dot per page, on the pages themselves.
  if (pageCount_ > 1 && stackDepth_ == 0) {
    const int dotsW = pageCount_ * 6 - 2;
    const int x0 = right - dotsW;
    for (int i = 0; i < pageCount_; ++i) {
      canvas.fillRect(x0 + i * 6, 5, 4, 4, i == page_ ? kAccent : kLine);
    }
    right = x0 - 8;
  }

  const int titleX = kMargin + pillW + 6;
  if (titled) {
    canvas.text({titleX, 0, right - titleX, kHeaderHeight - 1}, titled->title(), kText,
                Font::Small, Align::Left);
  }
}

void App::draw(Canvas& canvas) {
  canvas.clearClip();
  canvas.clear(kBg);
  if (splash_) {
    splash_->draw(canvas, {0, 0, Canvas::kWidth, Canvas::kHeight}, *this);
    return;
  }
  const Rect body{0, kBodyTop, Canvas::kWidth, Canvas::kHeight - kBodyTop};

  // Overlays draw over whatever is under them, so find the first screen that isn't one.
  int base = stackDepth_ - 1;
  while (base >= 0 && stack_[base]->overlay()) --base;
  Screen* underneath = base >= 0 ? stack_[base] : (pageCount_ > 0 ? pages_[page_] : nullptr);
  if (underneath) underneath->draw(canvas, body, *this);
  for (int i = base + 1; i < stackDepth_; ++i) {
    canvas.clearClip();
    stack_[i]->draw(canvas, body, *this);
  }
  canvas.clearClip();
  drawHeader(canvas, underneath);

  if (toast_[0] && static_cast<int32_t>(toastUntil_ - nowMs_) > 0) {
    const int w = Canvas::textWidth(toast_, Font::Small) + 16;
    const Rect box{(Canvas::kWidth - w) / 2, Canvas::kHeight - 22, w, 16};
    canvas.fillRect(box, kPanelHi);
    canvas.rect(box, kAccent);
    canvas.text(box, toast_, kWhite, Font::Small, Align::Center);
  }
}

}  // namespace ui
