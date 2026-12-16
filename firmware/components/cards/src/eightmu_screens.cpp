#include "cards/eightmu_screens.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ui/app.h"
#include "ui/theme.h"

namespace cards {
namespace {

constexpr int kAnalogCount = eightmu::kAnalogControls;
constexpr int kButtonCount = eightmu::kButtons;

const char* const kControlLabels[kAnalogCount] = {
    "Fader 1", "Fader 2", "Fader 3", "Fader 4", "Fader 5", "Fader 6", "Fader 7", "Fader 8",
    "Front",   "Back",    "Right",   "Left",    "Turn CW", "Turn CCW", "Upside down",
    "This way",
};
const char* const kButtonLabels[kButtonCount] = {"Button A", "Button B", "Button C", "Button D"};
const char* const kControlFields[4] = {"USB channel", "USB CC", "TRS channel", "TRS CC"};

int clampInt(int value, int low, int high) {
  return value < low ? low : (value > high ? high : value);
}

int directionOf(const ui::KeyAction& key) {
  switch (key.action) {
    case ui::Action::Inc:
    case ui::Action::Right: return 1;
    case ui::Action::Dec:
    case ui::Action::Left: return -1;
    default: return 0;
  }
}

void copyText(char* out, size_t size, const char* text) {
  std::snprintf(out, size, "%s", text);
}

const char* modeName(uint8_t mode) { return mode == 0 ? "Note" : "CC"; }

void formatControlOne(const eightmu::Control& c, char prefix, char* out, size_t size) {
  if (c.channel == 0) {
    std::snprintf(out, size, "%c off", prefix);
  } else {
    std::snprintf(out, size, "%c%u/%u", prefix, c.channel, c.cc);
  }
}

void formatControl(const eightmu::Control& usb, const eightmu::Control& trs, char* out,
                   size_t size) {
  char a[10];
  char b[10];
  formatControlOne(usb, 'U', a, sizeof(a));
  formatControlOne(trs, 'T', b, sizeof(b));
  std::snprintf(out, size, "%s %s", a, b);
}

void formatButtonOne(const eightmu::Button& b, char prefix, char* out, size_t size) {
  if (b.channel == 0) {
    std::snprintf(out, size, "%c off", prefix);
  } else {
    // The row has room for little more than the note or CC number. The button's page
    // shows the velocity or on value.
    std::snprintf(out, size, "%c %c%u", prefix, b.mode == 0 ? 'n' : 'c', b.paramA);
  }
}

void formatButton(const eightmu::Button& usb, const eightmu::Button& trs, char* out,
                  size_t size) {
  char a[16];
  char b[16];
  formatButtonOne(usb, 'U', a, sizeof(a));
  formatButtonOne(trs, 'T', b, sizeof(b));
  std::snprintf(out, size, "%s %s", a, b);
}

void centeredLine(ui::Canvas& canvas, int y, const char* text, uint8_t color) {
  canvas.text({0, y, ui::Canvas::kWidth, 12}, text, color, ui::Font::Small, ui::Align::Center);
}

void drawMessage(ui::Canvas& canvas, const ui::Rect& body, const char* first, const char* second,
                 const char* third, uint8_t firstColor) {
  int y = body.y + 25;
  centeredLine(canvas, y, first, firstColor);
  y += 16;
  centeredLine(canvas, y, second, ui::kTextDim);
  y += 16;
  centeredLine(canvas, y, third, ui::kTextDim);
}

}  // namespace

// ---- Monitor ----

namespace {

int buildMonitorRows(const EightMuModel::Status& s, ui::ListRow* rows) {
  int n = 0;
  for (int i = 0; i < kAnalogCount; ++i) {
    ui::ListRow& row = rows[n++];
    row.label = kControlLabels[i];
    const eightmu::Control& c = s.config.bank.usb[i];
    if (c.channel == 0) {
      copyText(row.value, sizeof(row.value), "off");
      row.valueColor = ui::kTextDim;
    } else if (!s.valuesSeen[i]) {
      copyText(row.value, sizeof(row.value), "-");
      row.valueColor = ui::kTextDim;
    } else {
      std::snprintf(row.value, sizeof(row.value), "%u", s.values[i]);
      row.bar = static_cast<float>(s.values[i]) / 127.0f;
      row.valueColor = ui::kText;
    }
  }
  for (int i = 0; i < kButtonCount; ++i) {
    ui::ListRow& row = rows[n++];
    row.label = kButtonLabels[i];
    const eightmu::Button& b = s.config.bank.usbButtons[i];
    if (b.channel == 0) {
      copyText(row.value, sizeof(row.value), "off");
      row.valueColor = ui::kTextDim;
    } else {
      copyText(row.value, sizeof(row.value), s.buttonsPressed[i] ? "down" : "up");
      row.valueColor = s.buttonsPressed[i] ? ui::kGood : ui::kTextDim;
    }
  }
  return n;
}

}  // namespace

bool EightMuMonitorScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  (void)app;
  const EightMuModel::Status s = model_.status();
  ui::ListRow rows[kAnalogCount + kButtonCount];
  const int count = buildMonitorRows(s, rows);
  return ui::moveSelection(key, rows, count, selected_);
}

void EightMuMonitorScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  const EightMuModel::Status s = model_.status();
  if (!s.seen) {
    drawMessage(canvas, body, "No 8mu config", "Go back and reload", "", ui::kText);
    return;
  }
  ui::ListRow rows[kAnalogCount + kButtonCount];
  const int count = buildMonitorRows(s, rows);
  ui::drawList(canvas, body.inset(2), rows, count, selected_, scroll_);
}

// ---- One control ----

void ControlScreen::begin(eightmu::Config* config, int index) {
  config_ = config;
  index_ = clampInt(index, 0, kAnalogCount - 1);
  std::snprintf(title_, sizeof(title_), "%s", kControlLabels[index_]);
  selected_ = 0;
  scroll_ = 0;
}

void ControlScreen::adjust(int row, int direction, bool big) {
  if (!config_) return;
  eightmu::Control& usb = config_->bank.usb[index_];
  eightmu::Control& trs = config_->bank.trs[index_];
  const int step = big ? 10 : 1;
  switch (row) {
    case kUsbChannel:
      usb.channel = static_cast<uint8_t>(clampInt(usb.channel + direction, 0, 16));
      break;
    case kUsbCc:
      usb.cc = static_cast<uint8_t>(clampInt(usb.cc + direction * step, 0, 127));
      break;
    case kTrsChannel:
      trs.channel = static_cast<uint8_t>(clampInt(trs.channel + direction, 0, 16));
      break;
    case kTrsCc:
      trs.cc = static_cast<uint8_t>(clampInt(trs.cc + direction * step, 0, 127));
      break;
    default:
      break;
  }
}

bool ControlScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  for (int i = 0; i < kRowCount; ++i) rows[i].label = kControlFields[i];
  if (ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  const int direction = directionOf(key);
  if (direction != 0) {
    adjust(selected_, direction, key.big);
    return true;
  }
  if (key.action != ui::Action::Enter) return false;

  if (!config_) return true;
  const eightmu::Control& usb = config_->bank.usb[index_];
  const eightmu::Control& trs = config_->bank.trs[index_];
  char initial[8];
  const int value = selected_ == kUsbChannel ? usb.channel
                    : selected_ == kUsbCc    ? usb.cc
                    : selected_ == kTrsChannel ? trs.channel
                                               : trs.cc;
  std::snprintf(initial, sizeof(initial), "%d", value);
  app.editText(kControlFields[selected_], initial, this, selected_, 3);
  return true;
}

void ControlScreen::onText(int id, const char* text, ui::App& app) {
  (void)app;
  if (!config_) return;
  const int value = std::atoi(text);
  eightmu::Control& usb = config_->bank.usb[index_];
  eightmu::Control& trs = config_->bank.trs[index_];
  switch (id) {
    case kUsbChannel: usb.channel = static_cast<uint8_t>(clampInt(value, 0, 16)); break;
    case kUsbCc: usb.cc = static_cast<uint8_t>(clampInt(value, 0, 127)); break;
    case kTrsChannel: trs.channel = static_cast<uint8_t>(clampInt(value, 0, 16)); break;
    case kTrsCc: trs.cc = static_cast<uint8_t>(clampInt(value, 0, 127)); break;
    default: break;
  }
}

void ControlScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  ui::ListRow rows[kRowCount];
  for (int i = 0; i < kRowCount; ++i) rows[i].label = kControlFields[i];
  if (!config_) return;
  const eightmu::Control& usb = config_->bank.usb[index_];
  const eightmu::Control& trs = config_->bank.trs[index_];
  const uint8_t channels[4] = {usb.channel, usb.cc, trs.channel, trs.cc};
  for (int i = 0; i < kRowCount; ++i) {
    std::snprintf(rows[i].value, sizeof(rows[i].value), "%u", channels[i]);
    if ((i == kUsbChannel || i == kTrsChannel) && channels[i] == 0) {
      copyText(rows[i].value, sizeof(rows[i].value), "off");
      rows[i].valueColor = ui::kTextDim;
    }
  }
  ui::drawList(canvas, body.inset(2), rows, kRowCount, selected_, scroll_);
}

// ---- Controls ----

void ControlsScreen::begin(eightmu::Config* config) {
  config_ = config;
  selected_ = 0;
  scroll_ = 0;
}

bool ControlsScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kAnalogCount];
  for (int i = 0; i < kAnalogCount; ++i) rows[i].label = kControlLabels[i];
  if (ui::moveSelection(key, rows, kAnalogCount, selected_)) return true;
  if (key.action != ui::Action::Enter || !config_) return false;
  edit_.begin(config_, selected_);
  app.push(&edit_);
  return true;
}

void ControlsScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  if (!config_) return;
  ui::ListRow rows[kAnalogCount];
  for (int i = 0; i < kAnalogCount; ++i) {
    rows[i].label = kControlLabels[i];
    formatControl(config_->bank.usb[i], config_->bank.trs[i], rows[i].value,
                  sizeof(rows[i].value));
    if (config_->bank.usb[i].channel == 0 && config_->bank.trs[i].channel == 0) {
      rows[i].valueColor = ui::kTextDim;
    }
  }
  ui::drawList(canvas, body.inset(2), rows, kAnalogCount, selected_, scroll_);
}

// ---- One button ----

void ButtonScreen::begin(eightmu::Config* config, int index) {
  config_ = config;
  index_ = clampInt(index, 0, kButtonCount - 1);
  std::snprintf(title_, sizeof(title_), "%s", kButtonLabels[index_]);
  selected_ = 0;
  scroll_ = 0;
}

void ButtonScreen::adjust(int row, int direction, bool big) {
  if (!config_) return;
  eightmu::Button& usb = config_->bank.usbButtons[index_];
  eightmu::Button& trs = config_->bank.trsButtons[index_];
  const int step = big ? 10 : 1;
  switch (row) {
    case kUsbChannel:
      usb.channel = static_cast<uint8_t>(clampInt(usb.channel + direction, 0, 16));
      break;
    case kUsbMode: usb.mode = usb.mode ? 0 : 1; break;
    case kUsbParamA:
      usb.paramA = static_cast<uint8_t>(clampInt(usb.paramA + direction * step, 0, 127));
      break;
    case kUsbParamB:
      usb.paramB = static_cast<uint8_t>(clampInt(usb.paramB + direction * step, 0, 127));
      break;
    case kTrsChannel:
      trs.channel = static_cast<uint8_t>(clampInt(trs.channel + direction, 0, 16));
      break;
    case kTrsMode: trs.mode = trs.mode ? 0 : 1; break;
    case kTrsParamA:
      trs.paramA = static_cast<uint8_t>(clampInt(trs.paramA + direction * step, 0, 127));
      break;
    case kTrsParamB:
      trs.paramB = static_cast<uint8_t>(clampInt(trs.paramB + direction * step, 0, 127));
      break;
    default:
      break;
  }
}

bool ButtonScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  for (int i = 0; i < kRowCount; ++i) rows[i].label = "field";
  if (ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  if (!config_) return true;

  const int direction = directionOf(key);
  if (direction != 0 || key.action == ui::Action::Enter) {
    if (selected_ == kUsbMode || selected_ == kTrsMode) {
      adjust(selected_, 1, false);
      return true;
    }
    if (direction != 0) {
      adjust(selected_, direction, key.big);
      return true;
    }
    const eightmu::Button& usb = config_->bank.usbButtons[index_];
    const eightmu::Button& trs = config_->bank.trsButtons[index_];
    const int value = selected_ == kUsbChannel ? usb.channel
                      : selected_ == kUsbParamA ? usb.paramA
                      : selected_ == kUsbParamB ? usb.paramB
                      : selected_ == kTrsChannel ? trs.channel
                      : selected_ == kTrsParamA ? trs.paramA
                                                 : trs.paramB;
    char initial[8];
    std::snprintf(initial, sizeof(initial), "%d", value);
    const char* prompt = selected_ == kUsbChannel || selected_ == kTrsChannel
                             ? "Channel"
                             : (selected_ == kUsbParamA || selected_ == kTrsParamA
                                    ? "Note or CC"
                                    : "Velocity or value");
    app.editText(prompt, initial, this, selected_, 3);
    return true;
  }
  return false;
}

void ButtonScreen::onText(int id, const char* text, ui::App& app) {
  (void)app;
  if (!config_) return;
  const int value = std::atoi(text);
  eightmu::Button& usb = config_->bank.usbButtons[index_];
  eightmu::Button& trs = config_->bank.trsButtons[index_];
  switch (id) {
    case kUsbChannel: usb.channel = static_cast<uint8_t>(clampInt(value, 0, 16)); break;
    case kUsbParamA: usb.paramA = static_cast<uint8_t>(clampInt(value, 0, 127)); break;
    case kUsbParamB: usb.paramB = static_cast<uint8_t>(clampInt(value, 0, 127)); break;
    case kTrsChannel: trs.channel = static_cast<uint8_t>(clampInt(value, 0, 16)); break;
    case kTrsParamA: trs.paramA = static_cast<uint8_t>(clampInt(value, 0, 127)); break;
    case kTrsParamB: trs.paramB = static_cast<uint8_t>(clampInt(value, 0, 127)); break;
    default: break;
  }
}

void ButtonScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  if (!config_) return;
  const eightmu::Button& usb = config_->bank.usbButtons[index_];
  const eightmu::Button& trs = config_->bank.trsButtons[index_];
  ui::ListRow rows[kRowCount];
  const char* labels[kRowCount] = {
      "USB channel", "USB mode",
      usb.mode == 0 ? "USB note number" : "USB controller",
      usb.mode == 0 ? "USB velocity" : "USB on value",
      "TRS channel", "TRS mode",
      trs.mode == 0 ? "TRS note number" : "TRS controller",
      trs.mode == 0 ? "TRS velocity" : "TRS on value",
  };
  for (int i = 0; i < kRowCount; ++i) rows[i].label = labels[i];
  std::snprintf(rows[kUsbChannel].value, sizeof(rows[kUsbChannel].value), "%u", usb.channel);
  copyText(rows[kUsbMode].value, sizeof(rows[kUsbMode].value), modeName(usb.mode));
  std::snprintf(rows[kUsbParamA].value, sizeof(rows[kUsbParamA].value), "%u", usb.paramA);
  std::snprintf(rows[kUsbParamB].value, sizeof(rows[kUsbParamB].value), "%u", usb.paramB);
  std::snprintf(rows[kTrsChannel].value, sizeof(rows[kTrsChannel].value), "%u", trs.channel);
  copyText(rows[kTrsMode].value, sizeof(rows[kTrsMode].value), modeName(trs.mode));
  std::snprintf(rows[kTrsParamA].value, sizeof(rows[kTrsParamA].value), "%u", trs.paramA);
  std::snprintf(rows[kTrsParamB].value, sizeof(rows[kTrsParamB].value), "%u", trs.paramB);
  if (usb.channel == 0) {
    for (int i = kUsbMode; i <= kUsbParamB; ++i) rows[i].valueColor = ui::kTextDim;
  }
  if (trs.channel == 0) {
    for (int i = kTrsMode; i <= kTrsParamB; ++i) rows[i].valueColor = ui::kTextDim;
  }
  ui::drawList(canvas, body.inset(2), rows, kRowCount, selected_, scroll_);
}

// ---- Buttons ----

void ButtonsScreen::begin(eightmu::Config* config) {
  config_ = config;
  selected_ = 0;
  scroll_ = 0;
}

bool ButtonsScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kButtonCount];
  for (int i = 0; i < kButtonCount; ++i) rows[i].label = kButtonLabels[i];
  if (ui::moveSelection(key, rows, kButtonCount, selected_)) return true;
  if (key.action != ui::Action::Enter || !config_) return false;
  edit_.begin(config_, selected_);
  app.push(&edit_);
  return true;
}

void ButtonsScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  if (!config_) return;
  ui::ListRow rows[kButtonCount];
  for (int i = 0; i < kButtonCount; ++i) {
    rows[i].label = kButtonLabels[i];
    formatButton(config_->bank.usbButtons[i], config_->bank.trsButtons[i], rows[i].value,
                 sizeof(rows[i].value));
    if (config_->bank.usbButtons[i].channel == 0 &&
        config_->bank.trsButtons[i].channel == 0) {
      rows[i].valueColor = ui::kTextDim;
    }
  }
  ui::drawList(canvas, body.inset(2), rows, kButtonCount, selected_, scroll_);
}

// ---- Options ----

bool EightMuOptionsScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  (void)app;
  ui::ListRow rows[kRowCount];
  for (int i = 0; i < kRowCount; ++i) rows[i].label = "field";
  if (ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  if (!config_) return false;
  const bool change = directionOf(key) != 0 || key.action == ui::Action::Enter;
  if (!change) return false;
  switch (selected_) {
    case kLedFlash: config_->ledFlash = !config_->ledFlash; break;
    case kRotate: config_->controllerFlip = !config_->controllerFlip; break;
    case kMidiThru: config_->midiThru = !config_->midiThru; break;
    case kTrsType: config_->trsMode = config_->trsMode ? 0 : 1; break;
    default: break;
  }
  return true;
}

void EightMuOptionsScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  if (!config_) return;
  ui::ListRow rows[kRowCount];
  rows[kLedFlash].label = "LED flash";
  copyText(rows[kLedFlash].value, sizeof(rows[kLedFlash].value),
           config_->ledFlash ? "On" : "Off");
  rows[kRotate].label = "Rotate 180";
  copyText(rows[kRotate].value, sizeof(rows[kRotate].value),
           config_->controllerFlip ? "On" : "Off");
  rows[kMidiThru].label = "MIDI thru";
  copyText(rows[kMidiThru].value, sizeof(rows[kMidiThru].value),
           config_->midiThru ? "On" : "Off");
  rows[kTrsType].label = "TRS type";
  copyText(rows[kTrsType].value, sizeof(rows[kTrsType].value),
           config_->trsMode ? "Type B" : "Type A");
  ui::drawList(canvas, body.inset(2), rows, kRowCount, selected_, scroll_);
}

// ---- The page ----

bool EightMuScreen::dirty() const { return loaded_ && !eightmu::sameSettings(editing_, saved_); }

bool EightMuScreen::ready() const {
  if (!loaded_) return false;
  return eightmu::support(editing_) == eightmu::Support::Supported;
}

void EightMuScreen::copyFrom(const eightmu::Config& config) {
  editing_ = config;
  saved_ = config;
  loaded_ = true;
  remoteBankChanged_ = false;
}

void EightMuScreen::buildRows(ui::ListRow* rows, Row* ids) {
  int n = 0;
  auto add = [&](Row id, const char* label) -> ui::ListRow& {
    rows[n] = ui::ListRow{};
    rows[n].label = label;
    ids[n] = id;
    return rows[n++];
  };

  ui::ListRow& bank = add(kBank, "Bank");
  std::snprintf(bank.value, sizeof(bank.value), "%u of 8",
                static_cast<unsigned>(editing_.bankIndex) + 1);
  bank.valueColor = pending_ == Pending::Bank ? ui::kInfo : ui::kText;
  bank.opens = true;

  const eightmu::Config& c = editing_;
  const EightMuModel::BackupStatus backup = model_.backupStatus();
  char version[20];
  std::snprintf(version, sizeof(version), "%s %u.%u.%u", c.samd21 ? "v1" : "v2", c.major,
                c.minor, c.patch);
  ui::ListRow& status = add(kStatus, "Status");
  if (backup.busy() || backup.state == EightMuModel::BackupState::Failed) {
    copyText(status.value, sizeof(status.value), backup.message);
    status.valueColor = backup.state == EightMuModel::BackupState::Failed ? ui::kBad : ui::kInfo;
  } else if (pending_ == Pending::Bank) {
    copyText(status.value, sizeof(status.value), "switching bank");
    status.valueColor = ui::kInfo;
  } else if (pending_ == Pending::Reload) {
    copyText(status.value, sizeof(status.value), "reading");
    status.valueColor = ui::kInfo;
  } else if (pending_ == Pending::Write) {
    copyText(status.value, sizeof(status.value), "writing");
    status.valueColor = ui::kInfo;
  } else if (remoteBankChanged_) {
    std::snprintf(status.value, sizeof(status.value), "8mu on bank %u",
                  static_cast<unsigned>(model_.status().config.bankIndex) + 1);
    status.valueColor = ui::kWarn;
  } else {
    std::snprintf(status.value, sizeof(status.value), "%s %s", version,
                  dirty() ? "unsaved" : "saved");
    status.valueColor = dirty() ? ui::kWarn : ui::kTextDim;
  }
  status.info = true;

  ui::ListRow& controls = add(kControls, "Faders & motion");
  copyText(controls.value, sizeof(controls.value), "16");
  controls.opens = true;

  ui::ListRow& buttons = add(kButtons, "Buttons");
  copyText(buttons.value, sizeof(buttons.value), "4");
  buttons.opens = true;

  ui::ListRow& options = add(kOptions, "Options");
  copyText(options.value, sizeof(options.value), c.trsMode ? "TRS B" : "TRS A");
  options.opens = true;

  ui::ListRow& monitor = add(kMonitor, "Monitor");
  copyText(monitor.value, sizeof(monitor.value), "Enter");
  monitor.opens = true;

  ui::ListRow& saveAll = add(kSaveAll, "Save all banks");
  copyText(saveAll.value, sizeof(saveAll.value), backup.busy() ? "busy" : "Enter");
  saveAll.valueColor = backup.busy() ? ui::kTextDim : ui::kText;
  saveAll.opens = !backup.busy();

  ui::ListRow& loadAll = add(kLoadAll, "Load all banks");
  copyText(loadAll.value, sizeof(loadAll.value), backup.busy() ? "busy" : "Enter");
  loadAll.valueColor = backup.busy() ? ui::kTextDim : ui::kText;
  loadAll.opens = !backup.busy();

  ui::ListRow& write = add(kWrite, "Write to 8mu");
  copyText(write.value, sizeof(write.value), dirty() ? "Enter" : "no changes");
  write.valueColor = dirty() ? ui::kGood : ui::kTextDim;
  write.opens = dirty();

  ui::ListRow& reload = add(kReload, "Reload from 8mu");
  copyText(reload.value, sizeof(reload.value), "Enter");
  reload.opens = true;
}

void EightMuScreen::beginReload(ui::App& app, bool discard) {
  if (dirty() && !discard) {
    app.confirm("Discard changes and reload?", this, kConfirmReload);
    return;
  }
  if (!model_.reload()) {
    app.toast("No 8mu");
    return;
  }
  pending_ = Pending::Reload;
  pendingAt_ = app.now();
  pendingRequested_ = true;
  app.toast("Reading 8mu");
}

void EightMuScreen::beginWrite(ui::App& app) {
  if (!ready()) {
    app.toast("No 8mu config");
    return;
  }
  if (!dirty()) {
    app.toast("No changes");
    return;
  }
  app.confirm("Write changes to the 8mu?", this, kConfirmWrite);
}

void EightMuScreen::sendWrite(ui::App& app) {
  if (!ready() || !dirty()) return;
  const EightMuModel::Status st = model_.status();
  if (st.seen && st.config.bankIndex != editing_.bankIndex) {
    app.toast("8mu is on another bank");
    return;
  }
  if (!model_.write(editing_)) {
    app.toast("No 8mu");
    return;
  }
  expected_ = editing_;
  pending_ = Pending::Write;
  pendingAt_ = app.now();
  pendingRequested_ = false;
  app.toast("Writing 8mu");
}

void EightMuScreen::beginBankChange(int bank, ui::App& app) {
  if (pending_ != Pending::None || !ready()) return;
  if (bank < 0 || bank >= eightmu::kBankCount || bank == editing_.bankIndex) return;
  if (dirty()) {
    pendingBank_ = bank;
    app.confirm("Discard changes and switch bank?", this, kConfirmBank);
    return;
  }
  sendBankChange(bank, app);
}

void EightMuScreen::sendBankChange(int bank, ui::App& app) {
  if (bank < 0 || bank >= eightmu::kBankCount) return;
  if (!model_.selectBank(static_cast<uint8_t>(bank))) {
    app.toast("Couldn't switch bank");
    return;
  }
  pending_ = Pending::Bank;
  pendingBank_ = bank;
  pendingAt_ = app.now();
  pendingRequested_ = false;
  remoteBankChanged_ = false;
  app.toast("Switching bank");
}

bool EightMuScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  if (!ready()) {
    if (key.action == ui::Action::Enter) {
      beginReload(app, true);
      return true;
    }
    return false;
  }

  ui::ListRow rows[kRowCount];
  Row ids[kRowCount];
  buildRows(rows, ids);
  selected_ = clampInt(selected_, 0, kRowCount - 1);
  if (ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  if (pending_ != Pending::None || model_.backupStatus().busy()) return true;
  const Row row = ids[selected_];
  const int direction = directionOf(key);

  if (direction != 0) {
    if (row == kBank) {
      const int bank = (editing_.bankIndex + direction + eightmu::kBankCount) %
                       eightmu::kBankCount;
      beginBankChange(bank, app);
      return true;
    }
    return false;
  }
  if (key.action != ui::Action::Enter) return false;

  switch (row) {
    case kBank:
      beginBankChange((editing_.bankIndex + 1) % eightmu::kBankCount, app);
      return true;
    case kControls:
      controls_.begin(&editing_);
      app.push(&controls_);
      return true;
    case kButtons:
      buttons_.begin(&editing_);
      app.push(&buttons_);
      return true;
    case kOptions:
      options_.begin(&editing_);
      app.push(&options_);
      return true;
    case kMonitor:
      if (!ready()) {
        app.toast("No 8mu config");
      } else {
        app.push(&monitor_);
      }
      return true;
    case kSaveAll:
      if (!ready() || dirty()) {
        app.toast(dirty() ? "Write or reload first" : "No 8mu config");
      } else {
        app.confirm("Save all 8 banks to the SD card?", this, kConfirmSaveAll);
      }
      return true;
    case kLoadAll:
      if (!ready() || dirty()) {
        app.toast(dirty() ? "Write or reload first" : "No 8mu config");
      } else {
        app.confirm("Write all 8 banks from the SD card?", this, kConfirmLoadAll);
      }
      return true;
    case kWrite:
      beginWrite(app);
      return true;
    case kReload:
      beginReload(app, false);
      return true;
    default:
      return true;
  }
}

void EightMuScreen::onConfirm(int id, ui::App& app) {
  if (id == kConfirmWrite) {
    sendWrite(app);
  } else if (id == kConfirmReload) {
    beginReload(app, true);
  } else if (id == kConfirmBank) {
    sendBankChange(pendingBank_, app);
  } else if (id == kConfirmSaveAll) {
    app.toast(model_.saveAllBanks() ? "Saving all banks" : "Can't start the save");
  } else if (id == kConfirmLoadAll) {
    app.toast(model_.loadAllBanks() ? "Loading all banks" : "Can't start the load");
  }
}

void EightMuScreen::tick(uint32_t nowMs, ui::App& app) {
  const EightMuModel::BackupStatus backup = model_.backupStatus();
  if (backup.state != lastBackupState_) {
    lastBackupState_ = backup.state;
    if (backup.state == EightMuModel::BackupState::Saved ||
        backup.state == EightMuModel::BackupState::Loaded ||
        backup.state == EightMuModel::BackupState::Failed) {
      app.toast(backup.message);
    }
  }

  const EightMuModel::Status st = model_.status();
  if (!st.midi) {
    loaded_ = false;
    generation_ = 0;
    remoteBankChanged_ = false;
    pending_ = Pending::None;
    pendingBank_ = -1;
    pendingRequested_ = false;
    return;
  }
  if (!st.seen) {
    loaded_ = false;
    return;
  }

  const bool fresh = !loaded_;
  if (fresh || st.generation != generation_) {
    generation_ = st.generation;
    bool accepted = false;
    if (pending_ == Pending::Bank) {
      if (st.config.bankIndex == pendingBank_) {
        copyFrom(st.config);
        app.toast("Bank changed");
        pending_ = Pending::None;
        pendingBank_ = -1;
        accepted = true;
      }
    } else if (pending_ == Pending::Reload) {
      copyFrom(st.config);
      app.toast("Reloaded");
      pending_ = Pending::None;
      accepted = true;
    } else if (pending_ == Pending::Write) {
      if (eightmu::sameSettings(st.config, expected_)) {
        copyFrom(st.config);
        app.toast("Saved");
      } else {
        app.toast("8mu didn't take it");
      }
      pending_ = Pending::None;
      accepted = true;
    } else if (fresh || !dirty()) {
      copyFrom(st.config);
      accepted = true;
    }
    if (!accepted && pending_ == Pending::None && dirty() &&
        st.config.bankIndex != editing_.bankIndex) {
      remoteBankChanged_ = true;
      app.toast("8mu changed bank");
    }
  }

  if (pending_ != Pending::None) {
    if (!pendingRequested_ && nowMs - pendingAt_ >= 300) {
      if (model_.reload()) pendingRequested_ = true;
    }
    if (nowMs - pendingAt_ >= 3000) {
      app.toast(pending_ == Pending::Write ? "No reply; not saved" : "No reply from 8mu");
      pending_ = Pending::None;
      pendingBank_ = -1;
      pendingRequested_ = false;
    }
  } else if (remoteBankChanged_ && st.config.bankIndex == editing_.bankIndex) {
    remoteBankChanged_ = false;
  }
}

void EightMuScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  const EightMuModel::Status st = model_.status();
  if (!st.midi) {
    drawMessage(canvas, body, "No 8mu", "Plug it into the USB-C port", "Enter to look again",
                ui::kText);
    return;
  }
  if (!st.seen) {
    drawMessage(canvas, body, "Looking for an 8mu", "Check its USB cable and power",
                "Enter to ask again", ui::kText);
    return;
  }
  if (!loaded_) {
    drawMessage(canvas, body, "Reading 8mu", "", "", ui::kText);
    return;
  }
  if (eightmu::support(editing_) == eightmu::Support::NeedsFirmware15) {
    char version[20];
    std::snprintf(version, sizeof(version), "8mu v1 %u.%u.%u", editing_.major, editing_.minor,
                  editing_.patch);
    drawMessage(canvas, body, version, "Needs firmware 1.5 or newer",
                "Reload after updating it", ui::kBad);
    return;
  }

  ui::ListRow rows[kRowCount];
  Row ids[kRowCount];
  buildRows(rows, ids);
  selected_ = clampInt(selected_, 0, kRowCount - 1);
  ui::drawList(canvas, body.inset(2), rows, kRowCount, selected_, scroll_);
}

}  // namespace cards
