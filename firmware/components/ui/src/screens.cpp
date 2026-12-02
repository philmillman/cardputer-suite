#include "ui/screens.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "ui/app.h"

namespace ui {
namespace {

void copyText(char* out, size_t size, const char* text) {
  std::snprintf(out, size, "%s", text ? text : "");
}

int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

// Left and Right change a value the same way Dec and Inc do.
int directionOf(const KeyAction& key) {
  switch (key.action) {
    case Action::Inc:
    case Action::Right: return 1;
    case Action::Dec:
    case Action::Left: return -1;
    default: return 0;
  }
}

}  // namespace

void formatVolume(uint8_t reg, char* out, int size) {
  if (reg == 0) {
    std::snprintf(out, static_cast<size_t>(size), "mute");
    return;
  }
  const int halfDb = static_cast<int>(reg) - kVolumeUnity;
  const int whole = (halfDb < 0 ? -halfDb : halfDb) / 2;
  std::snprintf(out, static_cast<size_t>(size), "%c%d.%d dB", halfDb < 0 ? '-' : '+', whole,
                (halfDb % 2) ? 5 : 0);
}

void formatBattery(const SystemStatus& status, char* out, int size, uint8_t& color) {
  const int volts = status.batteryMv / 1000;
  const int centivolts = (status.batteryMv % 1000) / 10;
  switch (status.batteryState) {
    case BatteryState::OnBattery:
      std::snprintf(out, static_cast<size_t>(size), "%d%%  %d.%02dV", status.batteryPercent,
                    volts, centivolts);
      color = batteryColor(status.batteryPercent);
      break;
    case BatteryState::Charging:
      // The charge current lifts the voltage, so no percentage.
      std::snprintf(out, static_cast<size_t>(size), "charging  %d.%02dV", volts,
                    centivolts);
      color = kWarn;
      break;
    case BatteryState::SwitchedOff:
      // On USB with the battery disconnected, so the voltage is USB's, not the battery's.
      // It only charges with the switch on.
      std::snprintf(out, static_cast<size_t>(size), "switched off  %d.%02dV", volts,
                    centivolts);
      color = kInfo;
      break;
    default:
      copyText(out, static_cast<size_t>(size), "-");
      color = kTextDim;
      break;
  }
}

// ---- Splash ----

void SplashScreen::setStatus(const char* text) { copyText(status_, sizeof(status_), text); }
void SplashScreen::setHint(const char* text) { copyText(hint_, sizeof(hint_), text); }

void SplashScreen::addMessage(const char* text, uint8_t color) {
  if (count_ == kMaxMessages) {
    for (int i = 1; i < kMaxMessages; ++i) {
      std::memcpy(messages_[i - 1], messages_[i], sizeof(messages_[i]));
      colors_[i - 1] = colors_[i];
    }
    --count_;
  }
  copyText(messages_[count_], sizeof(messages_[count_]), text);
  colors_[count_] = color;
  ++count_;
}

// ---- Confirm dialog ----

void ConfirmDialog::open(const char* question, Screen* owner, int id) {
  copyText(question_, sizeof(question_), question);
  owner_ = owner;
  id_ = id;
  yes_ = false;
}

bool ConfirmDialog::onKey(const KeyAction& key, App& app) {
  switch (key.action) {
    case Action::Left:
    case Action::Right:
    case Action::Inc:
    case Action::Dec:
      yes_ = !yes_;
      return true;
    case Action::Back:
      app.pop();
      return true;
    case Action::Char:
      if (key.ch == 'y') break;
      if (key.ch == 'n') app.pop();
      return true;
    case Action::Enter:
      if (!yes_) {
        app.pop();
        return true;
      }
      break;
    default:
      return true;
  }
  app.pop();
  if (owner_) owner_->onConfirm(id_, app);
  return true;
}

void ConfirmDialog::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  const int w = std::max(160, Canvas::textWidth(question_, Font::Small) + 24);
  const Rect box{(body.w - w) / 2, body.y + 22, w, 62};
  canvas.fillRect(box.x + 3, box.y + 3, box.w, box.h, kBlack);  // shadow
  drawPanel(canvas, box, "Confirm", kAccent);
  canvas.text({box.x, box.y + 18, box.w, 12}, question_, kWhite, Font::Small, Align::Center);
  const Rect no{box.x + box.w / 2 - 54, box.bottom() - 22, 46, 15};
  const Rect yes{box.x + box.w / 2 + 8, box.bottom() - 22, 46, 15};
  canvas.fillRect(no, yes_ ? kPanelHi : kAccent);
  canvas.text(no, "No", yes_ ? kText : kBlack, Font::Small, Align::Center);
  canvas.fillRect(yes, yes_ ? kAccent : kPanelHi);
  canvas.text(yes, "Yes", yes_ ? kBlack : kText, Font::Small, Align::Center);
}

// ---- Text entry ----

namespace {

// What Shift gives on a US keyboard, which is what the Cardputer's keycaps show. Only the
// keys the Cardputer has. ` is Cancel, so it and ~ can't be typed.
char shifted(char c) {
  if (c >= 'a' && c <= 'z') return static_cast<char>(c - 'a' + 'A');
  static constexpr char kPairs[] = "1!2@3#4$5%6^7&8*9(0)-_=+[{]}\\|;:'\",<.>/?";
  for (int i = 0; kPairs[i] && kPairs[i + 1]; i += 2) {
    if (kPairs[i] == c) return kPairs[i + 1];
  }
  return c;
}

}  // namespace

void TextEntryDialog::open(const char* prompt, const char* initial, Screen* owner, int id,
                           int maxLength) {
  copyText(prompt_, sizeof(prompt_), prompt);
  maxLength_ = clampInt(maxLength, 1, kMaxLength);
  copyText(text_, sizeof(text_), initial);
  text_[maxLength_] = '\0';
  owner_ = owner;
  id_ = id;
}

bool TextEntryDialog::onKey(const KeyAction& key, App& app) {
  const size_t length = std::strlen(text_);
  switch (key.action) {
    case Action::Back:
      if (key.ch == kKeyDelete) {
        if (length > 0) text_[length - 1] = '\0';
      } else {
        app.pop();
      }
      return true;
    case Action::Enter:
      app.pop();
      if (owner_) owner_->onText(id_, text_, app);
      return true;
    default:
      break;
  }
  // On a play view only Char reports releases, and only presses type.
  if (!key.pressed || length >= static_cast<size_t>(maxLength_)) return true;
  char c = 0;
  if (key.action == Action::Char) c = key.ch;
  if (key.action == Action::Inc) c = '=';
  if (key.action == Action::Dec) c = '-';
  if (c >= 0x20 && c <= 0x7E) {
    if (key.shift) c = shifted(c);
    text_[length] = c;
    text_[length + 1] = '\0';
  }
  return true;
}

void TextEntryDialog::draw(Canvas& canvas, const Rect& body, App& app) {
  const Rect box{kMargin + 10, body.y + 18, body.w - 2 * (kMargin + 10), 70};
  canvas.fillRect(box.x + 3, box.y + 3, box.w, box.h, kBlack);
  drawPanel(canvas, box, prompt_, kAccent);
  const Rect field{box.x + 8, box.y + 22, box.w - 16, 18};
  canvas.fillRect(field, kBg);
  canvas.rect(field, kLine);
  // Room for the text, leaving a character's width for the cursor.
  const int fit = (field.w - 5 - 4 - 2) / Canvas::charWidth(Font::Small);
  const int length = static_cast<int>(std::strlen(text_));
  // Past the end of the box, the tail, so what's being typed stays in view.
  const char* shown = length > fit ? text_ + (length - fit) : text_;
  const int w = canvas.text(field.x + 5, field.y + 5, shown, kWhite);
  // A blinking cursor.
  if ((app.now() / 400) % 2 == 0) canvas.fillRect(field.x + 6 + w, field.y + 4, 2, 10, kAccent);
  if (maxLength_ > kDefaultLength) {
    char count[12];
    std::snprintf(count, sizeof(count), "%d/%d", length, maxLength_);
    canvas.text({field.x, field.bottom() + 2, field.w, 8}, count, kTextDim, Font::Small,
                Align::Right);
  }
  canvas.text({box.x, box.bottom() - 16, box.w, 10}, "Enter saves   ` cancels", kTextDim,
              Font::Small, Align::Center);
}

// ---- Mode menu ----

namespace {

// This firmware's modes, then the other firmware when the board has one.
int menuRows(App& app) {
  return static_cast<int>(Mode::kCount) + (app.system().otherFirmware() ? 1 : 0);
}

}  // namespace

bool ModeMenuScreen::onKey(const KeyAction& key, App& app) {
  constexpr int kModes = static_cast<int>(Mode::kCount);
  const int rows = menuRows(app);
  switch (key.action) {
    case Action::Up:
      selected_ = clampInt(selected_ - 1, 0, rows - 1);
      return true;
    case Action::Down:
      selected_ = clampInt(selected_ + 1, 0, rows - 1);
      return true;
    case Action::Enter: {
      selected_ = clampInt(selected_, 0, rows - 1);
      char question[40];
      if (selected_ == kModes) {
        std::snprintf(question, sizeof(question), "Restart into %s?",
                      app.system().otherFirmware()->name);
        app.confirm(question, this, selected_);
        return true;
      }
      const Mode mode = static_cast<Mode>(selected_);
      if (mode == app.system().mode()) {
        app.pop();
        return true;
      }
      std::snprintf(question, sizeof(question), "Restart into %s?", modeName(mode));
      app.confirm(question, this, selected_);
      return true;
    }
    default:
      return false;
  }
}

void ModeMenuScreen::onConfirm(int id, App& app) {
  if (id < static_cast<int>(Mode::kCount)) {
    app.system().requestMode(static_cast<Mode>(id));
    return;
  }
  switchFirmware(app);
}

void switchFirmware(App& app) {
  const OtherFirmware* other = app.system().otherFirmware();
  if (!other || app.system().switchFirmware()) return;
  char text[40];
  std::snprintf(text, sizeof(text), "Can't start %s", other->name);
  app.toast(text, 3000);
}

void ModeMenuScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  constexpr int kModes = static_cast<int>(Mode::kCount);
  const Mode current = app.system().mode();
  const OtherFirmware* other = app.system().otherFirmware();
  const int rows = menuRows(app);
  // Three rows fit with room to spare; a fourth needs them closer.
  const bool tight = rows > 3;
  const int rowH = tight ? 26 : 30;
  const int gap = tight ? 2 : 4;
  for (int i = 0; i < rows; ++i) {
    const bool isOther = i == kModes;
    const Rect row{kMargin, body.y + (tight ? 2 : 4) + i * (rowH + gap), body.w - 2 * kMargin,
                   rowH};
    const bool selected = i == selected_;
    canvas.fillRect(row, selected ? kPanelHi : kPanel);
    if (selected) canvas.fillRect(row.x, row.y, 3, row.h, kAccent);
    const int nameY = row.y + (tight ? 3 : 5);
    const int detailY = row.y + (tight ? 18 : 21);
    if (isOther) {
      canvas.text(row.x + 10, nameY, other->name, selected ? kWhite : kText, Font::Medium);
      canvas.text(row.x + 10, detailY, other->description, kTextDim);
      continue;
    }
    const Mode mode = static_cast<Mode>(i);
    canvas.text(row.x + 10, nameY, modeName(mode), selected ? kWhite : kText, Font::Medium);
    canvas.text(row.x + 10, detailY, modeDescription(mode), kTextDim);
    if (mode == current) {
      canvas.text({row.x, row.y + 4, row.w - 8, 10}, "current", kGood, Font::Small,
                  Align::Right);
    }
  }
}

// ---- Placeholder ----

void PlaceholderScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  canvas.text({body.x, body.y + 30, body.w, 16}, heading_, kText, Font::Medium,
              Align::Center);
  canvas.text({body.x + kMargin, body.y + 58, body.w - 2 * kMargin, 10}, detail_, kTextDim,
              Font::Small, Align::Center);
  canvas.text({body.x, body.bottom() - 16, body.w, 10}, "Tab: next page   Fn+`: modes",
              kTextDim, Font::Small, Align::Center);
}

// ---- Diagnostics ----

int DiagnosticsScreen::build(App& app, ListRow* rows) {
  const SystemStatus& s = app.status();
  int n = 0;
  auto add = [&](const char* label) -> ListRow& {
    rows[n] = ListRow{};
    rows[n].label = label;
    return rows[n++];
  };
  auto stack = [](char* out, size_t size, int bytes) {
    if (bytes < 0) {
      std::snprintf(out, size, "-");
    } else {
      std::snprintf(out, size, "%d", bytes);
    }
  };

  if (s.audioRunning) {
    ListRow& avg = add("CPU average");
    std::snprintf(avg.value, sizeof(avg.value), "%d%%", s.cpuAverage);
    avg.bar = static_cast<float>(s.cpuAverage) / 100.0f;
    ListRow& peak = add("CPU peak");
    std::snprintf(peak.value, sizeof(peak.value), "%d%%", s.cpuPeak);
    peak.bar = static_cast<float>(s.cpuPeak) / 100.0f;
    // docs/bringup.md: the peak has to stay under 70%.
    peak.valueColor = s.cpuPeak >= 70 ? kBad : (s.cpuPeak >= 55 ? kWarn : kText);
    ListRow& voices = add("Voices");
    std::snprintf(voices.value, sizeof(voices.value), "%d", s.voices);
    ListRow& under = add("Underruns");
    std::snprintf(under.value, sizeof(under.value), "%lu",
                  static_cast<unsigned long>(s.underruns));
    under.valueColor = s.underruns ? kBad : kGood;
  } else {
    ListRow& audio = add("Audio");
    copyText(audio.value, sizeof(audio.value), "off in this mode");
    audio.valueColor = kTextDim;
  }
  ListRow& heap = add("Heap free");
  std::snprintf(heap.value, sizeof(heap.value), "%luK  min %luK",
                static_cast<unsigned long>(s.freeHeap / 1024),
                static_cast<unsigned long>(s.minFreeHeap / 1024));
  ListRow& stacks = add("Stack free");
  char a[8], q[8], u[8];
  stack(a, sizeof(a), s.stackAudio);
  stack(q, sizeof(q), s.stackSequencer);
  stack(u, sizeof(u), s.stackUi);
  std::snprintf(stacks.value, sizeof(stacks.value), "%s/%s/%s", a, q, u);
  ListRow& stackKey = add("  audio/seq/ui");
  stackKey.info = true;
  ListRow& usb = add("MIDI in");
  std::snprintf(usb.value, sizeof(usb.value), "USB %lu  DIN %lu",
                static_cast<unsigned long>(s.usbEvents), static_cast<unsigned long>(s.dinEvents));
  ListRow& key = add("Last key");
  copyText(key.value, sizeof(key.value), s.lastKey);
  ListRow& up = add("Uptime");
  std::snprintf(up.value, sizeof(up.value), "%lu:%02lu:%02lu",
                static_cast<unsigned long>(s.uptimeSeconds / 3600),
                static_cast<unsigned long>(s.uptimeSeconds / 60 % 60),
                static_cast<unsigned long>(s.uptimeSeconds % 60));
  return n;
}

bool DiagnosticsScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kRows];
  const int n = build(app, rows);
  return moveSelection(key, rows, n, selected_);
}

void DiagnosticsScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  ListRow rows[kRows];
  const int n = build(app, rows);
  selected_ = clampInt(selected_, 0, n - 1);
  drawList(canvas, body.inset(2), rows, n, selected_, scroll_);
}

// ---- System ----

void formatMotion(const SystemStatus& s, char* out, int size) {
  if (!s.motionPresent) {
    copyText(out, size, "none");
    return;
  }
  std::snprintf(out, size, "X %+d  Y %+d deg", s.motionRoll, s.motionPitch);
}

void SystemScreen::build(App& app, ListRow* rows) {
  const SystemStatus& s = app.status();
  SystemModel& system = app.system();
  for (int i = 0; i < kRowCount; ++i) rows[i] = ListRow{};

  ListRow& role = rows[kUsbRole];
  role.label = "USB role";
  copyText(role.value, sizeof(role.value), s.usbRole == UsbRole::Host ? "Host" : "Device");
  role.opens = true;

  ListRow& state = rows[kUsbState];
  state.label = s.usbRole == UsbRole::Host ? "USB device" : "Connection";
  state.info = true;
  if (s.usbRole == UsbRole::Host) {
    if (!s.hostAttached) {
      copyText(state.value, sizeof(state.value), "none");
      state.valueColor = kTextDim;
    } else if (!s.hostMidi) {
      std::snprintf(state.value, sizeof(state.value), "%04X:%04X not MIDI", s.vid, s.pid);
      state.valueColor = kWarn;
    } else {
      copyText(state.value, sizeof(state.value), s.product[0] ? s.product : "MIDI device");
      state.valueColor = kGood;
    }
  } else {
    copyText(state.value, sizeof(state.value), s.usbMounted ? "computer" : "none");
    state.valueColor = s.usbMounted ? kGood : kTextDim;
  }

  ListRow& traffic = rows[kUsbTraffic];
  traffic.label = "USB traffic";
  traffic.info = true;
  if (s.usbRole == UsbRole::Host) {
    std::snprintf(traffic.value, sizeof(traffic.value), "in %lu out %lu err %lu",
                  static_cast<unsigned long>(s.packetsIn),
                  static_cast<unsigned long>(s.packetsOut),
                  static_cast<unsigned long>(s.hostErrors));
    traffic.valueColor = s.hostErrors ? kWarn : kText;
  } else {
    std::snprintf(traffic.value, sizeof(traffic.value), "in %lu",
                  static_cast<unsigned long>(s.usbEvents));
  }

  ListRow& volume = rows[kVolume];
  volume.label = "Volume";
  formatVolume(system.volume(), volume.value, sizeof(volume.value));
  volume.bar = static_cast<float>(system.volume()) / 255.0f;

  ListRow& brightness = rows[kBrightness];
  brightness.label = "Brightness";
  std::snprintf(brightness.value, sizeof(brightness.value), "%d%%", system.brightness());
  brightness.bar = static_cast<float>(system.brightness()) / 100.0f;

  ListRow& sd = rows[kSdCard];
  sd.label = "SD card";
  copyText(sd.value, sizeof(sd.value), s.sd[0] ? s.sd : "-");
  sd.opens = true;

  ListRow& storage = rows[kStorage];
  storage.label = "Flash storage";
  copyText(storage.value, sizeof(storage.value), s.storage[0] ? s.storage : "-");
  storage.info = true;

  rows[kDiagnostics].label = "Diagnostics";
  rows[kDiagnostics].opens = true;
  rows[kFlasher].label = "Flash mode";
  copyText(rows[kFlasher].value, sizeof(rows[kFlasher].value), "restart");
  rows[kFlasher].valueColor = kTextDim;
  rows[kFlasher].opens = true;

  ListRow& sound = rows[kStartupSound];
  sound.label = "Startup sound";
  copyText(sound.value, sizeof(sound.value), system.startupSound() ? "On" : "Off");
  sound.valueColor = system.startupSound() ? kText : kTextDim;

  ListRow& wait = rows[kWaitForKey];
  wait.label = "Press any key";
  copyText(wait.value, sizeof(wait.value), system.waitForKey() ? "On" : "Off");
  wait.valueColor = system.waitForKey() ? kText : kTextDim;

  ListRow& rate = rows[kCcRate];
  rate.label = "CC rate";
  copyText(rate.value, sizeof(rate.value), system.fastCc() ? "Fast, USB only" : "Normal");

  ListRow& battery = rows[kBattery];
  battery.label = "Battery";
  battery.info = true;
  formatBattery(s, battery.value, sizeof(battery.value), battery.valueColor);

  ListRow& motion = rows[kMotion];
  motion.label = "Motion";
  formatMotion(s, motion.value, sizeof(motion.value));
  motion.valueColor = s.motionPresent ? kText : kTextDim;
  if (s.motionPresent) {
    motion.opens = true;  // Enter levels it
  } else {
    motion.info = true;
  }

  ListRow& version = rows[kVersion];
  version.label = "Firmware";
  copyText(version.value, sizeof(version.value), kFirmwareVersion);
  version.info = true;
  version.valueColor = kTextDim;
}

void SystemScreen::change(App& app, int direction, bool big) {
  SystemModel& system = app.system();
  switch (selected_) {
    case kVolume: {
      const int step = big ? 12 : 2;  // 6dB or 1dB
      system.setVolume(static_cast<uint8_t>(clampInt(system.volume() + direction * step, 0, 255)));
      break;
    }
    case kBrightness: {
      const int step = big ? 25 : 5;
      system.setBrightness(static_cast<uint8_t>(
          clampInt(system.brightness() + direction * step, kMinBrightness, 100)));
      break;
    }
    case kStartupSound:
      system.setStartupSound(!system.startupSound());
      break;
    case kWaitForKey:
      system.setWaitForKey(!system.waitForKey());
      break;
    case kCcRate:
      system.setFastCc(!system.fastCc());
      break;
    case kUsbRole: {
      const bool host = app.status().usbRole == UsbRole::Host;
      app.confirm(host ? "Restart as a USB device?" : "Restart as a USB host?", this,
                  kConfirmRole);
      break;
    }
    default:
      break;
  }
}

bool SystemScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kRowCount];
  build(app, rows);
  if (moveSelection(key, rows, kRowCount, selected_)) return true;
  const int direction = directionOf(key);
  if (direction != 0) {
    change(app, direction, key.big);
    return true;
  }
  if (key.action != Action::Enter) return false;
  switch (selected_) {
    case kUsbRole:
      change(app, 1, false);
      break;
    case kSdCard:
      app.system().runSdTest();
      app.toast("Testing SD card");
      break;
    case kMotion:
      if (!app.status().motionPresent) return false;
      app.system().levelMotion();
      app.toast("Level now");
      break;
    case kDiagnostics:
      app.push(&diagnostics_);
      break;
    case kFlasher:
      app.confirm("Restart into the flasher?", this, kConfirmFlasher);
      break;
    case kStartupSound:
    case kWaitForKey:
    case kCcRate:
      change(app, 1, false);
      break;
    default:
      break;
  }
  return true;
}

void SystemScreen::onConfirm(int id, App& app) {
  if (id == kConfirmRole) {
    const bool host = app.status().usbRole == UsbRole::Host;
    app.system().requestUsbRole(host ? UsbRole::Device : UsbRole::Host);
  } else if (id == kConfirmFlasher) {
    app.system().rebootToFlasher();
  }
}

void SystemScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  ListRow rows[kRowCount];
  build(app, rows);
  drawList(canvas, body.inset(2), rows, kRowCount, selected_, scroll_);
}

}  // namespace ui
