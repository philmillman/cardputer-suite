#include "ui/guitar_screens.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <strings.h>

#include "ui/app.h"
#include "ui/seq_mode.h"
#include "ui/theme.h"

namespace ui {
namespace {

constexpr char kPianoKeys[] = "awsedftgyhujkolp;";

int directionOf(const KeyAction& key) {
  switch (key.action) {
    case Action::Inc:
    case Action::Right: return 1;
    case Action::Dec:
    case Action::Left: return -1;
    default: return 0;
  }
}

void presetTag(bool user, int index, char* out, size_t size) {
  std::snprintf(out, size, "%c%02d", user ? 'U' : 'F', index + 1);
}

// Keeps the selection on a row that can be selected after the rows change.
void settleSelection(const ListRow* rows, int count, int& selected) {
  selected = std::clamp(selected, 0, count - 1);
  if (!rows[selected].info) return;
  for (int i = selected; i < count; ++i) {
    if (!rows[i].info) {
      selected = i;
      return;
    }
  }
  for (int i = selected; i >= 0; --i) {
    if (!rows[i].info) {
      selected = i;
      return;
    }
  }
}

}  // namespace

void describeEvent(const midi::Event& e, char* out, int size) {
  const auto n = static_cast<size_t>(size);
  const int ch = e.channel() + 1;
  char note[6];
  noteName(e.d1, note, sizeof(note));
  switch (e.type()) {
    case midi::kNoteOn:
      if (e.d2 == 0) {
        std::snprintf(out, n, "%d Off %s", ch, note);
      } else {
        std::snprintf(out, n, "%d On  %s %d", ch, note, e.d2);
      }
      return;
    case midi::kNoteOff: std::snprintf(out, n, "%d Off %s", ch, note); return;
    case midi::kControlChange: std::snprintf(out, n, "%d CC%d %d", ch, e.d1, e.d2); return;
    case midi::kProgramChange: std::snprintf(out, n, "%d PC %d", ch, e.d1); return;
    case midi::kPitchBend: std::snprintf(out, n, "%d Bend %+d", ch, e.bendValue()); return;
    case midi::kChannelPressure: std::snprintf(out, n, "%d Pres %d", ch, e.d1); return;
    case midi::kPolyPressure: std::snprintf(out, n, "%d PPres %s %d", ch, note, e.d2); return;
    default: std::snprintf(out, n, "%02X %02X %02X", e.status, e.d1, e.d2); return;
  }
}

// ---- Preset list ----

void PresetListScreen::reset() {
  ListRow rows[kMaxRows];
  int ids[kMaxRows];
  const int n = build(rows, ids);
  const SoundState& s = synth_.sound();
  const int current = s.user ? 100 + s.slot : s.base;
  for (int i = 0; i < n; ++i) {
    if (ids[i] == current) selected_ = i;
  }
}

int PresetListScreen::build(ListRow* rows, int* ids) const {
  const SoundState& s = synth_.sound();
  int n = 0;
  for (int i = 0; i < synth::kFactoryPresets; ++i) {
    ListRow& r = rows[n];
    r = ListRow{};
    r.label = synth::factoryPreset(i).name;
    presetTag(false, i, r.value, sizeof(r.value));
    r.valueColor = (!s.user && s.base == i) ? kAccent : kTextDim;
    ids[n++] = i;
  }
  for (int i = 0; i < kUserPresets; ++i) {
    const UserPreset& u = synth_.user(i);
    if (!u.used) continue;
    ListRow& r = rows[n];
    r = ListRow{};
    r.label = u.name;
    presetTag(true, i, r.value, sizeof(r.value));
    r.valueColor = (s.user && s.slot == i) ? kAccent : kTextDim;
    ids[n++] = 100 + i;
  }
  ListRow& r = rows[n];
  r = ListRow{};
  r.label = "Import from SD card";
  r.opens = true;
  ids[n++] = kImportId;
  return n;
}

bool PresetListScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kMaxRows];
  int ids[kMaxRows];
  const int n = build(rows, ids);
  if (moveSelection(key, rows, n, selected_)) return true;
  if (key.action != Action::Enter) return false;
  const int id = ids[std::clamp(selected_, 0, n - 1)];
  if (id == kImportId) {
    sdList_.refresh();
    app.push(&sdList_);
    return true;
  }
  if (id >= 100) {
    synth_.selectUser(id - 100);
  } else {
    synth_.selectFactory(id);
  }
  app.pop();
  return true;
}

void PresetListScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  ListRow rows[kMaxRows];
  int ids[kMaxRows];
  const int n = build(rows, ids);
  selected_ = std::clamp(selected_, 0, n - 1);
  drawList(canvas, body.inset(2), rows, n, selected_, scroll_);
}

// ---- Perform ----

bool PerformScreen::onKey(const KeyAction& key, App& app) {
  const int direction = directionOf(key);
  if (direction != 0) {
    synth_.step(direction);
    return true;
  }
  if (key.action == Action::Enter) {
    list_.reset();
    app.push(&list_);
    return true;
  }
  return false;
}

void PerformScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  const SoundState& s = synth_.sound();
  char text[40];

  // The preset.
  presetTag(s.user, s.user ? s.slot : s.base, text, sizeof(text));
  const Rect tag{kMargin, body.y + 4, 26, 16};
  canvas.fillRect(tag, s.user ? kInfo : kAccentDim);
  canvas.text(tag, text, s.user ? kBlack : kAccent, Font::Small, Align::Center);
  const int nameX = tag.right() + 6;
  const int nameW = canvas.text(nameX, body.y + 4, synth_.soundName(), kWhite, Font::Medium,
                                Canvas::kWidth - kMargin - nameX - 14);
  if (synth_.edited()) canvas.text(nameX + nameW + 2, body.y + 4, "*", kAccent, Font::Medium);
  if (s.user && synth_.user(s.slot).imported) {
    std::snprintf(text, sizeof(text), "from SD card");
  } else if (s.user) {
    std::snprintf(text, sizeof(text), "from %s", synth::factoryPreset(s.base).name);
  } else {
    std::snprintf(text, sizeof(text), "factory");
  }
  canvas.text(nameX, body.y + 23, text, kTextDim);

  // A meter for each string.
  StringView strings[synth::kVoices];
  synth_.backend().readStrings(strings);
  const int top = body.y + 38;
  const int meterH = 48;
  const int colW = (Canvas::kWidth - 2 * kMargin) / synth::kVoices;
  for (int i = 0; i < synth::kVoices; ++i) {
    const StringView& v = strings[i];
    const int x = kMargin + i * colW;
    canvas.fillRect(x + 2, top, colW - 4, meterH + 14, kPanel);
    const int barH = v.active ? std::max(1, v.level * meterH / 255) : 0;
    canvas.fillRect(x + 5, top + 3, 6, meterH - 6, kBg);
    canvas.fillRect(x + 5, top + 3 + (meterH - 6) - std::min(barH, meterH - 6), 6,
                    std::min(barH, meterH - 6), v.gate ? kAccent : kTextDim);
    if (v.active) {
      noteName(v.note, text, sizeof(text));
      canvas.text(x + 14, top + 5, text, v.gate ? kWhite : kTextDim);
      if (std::fabs(v.bend) >= 0.05f) {
        std::snprintf(text, sizeof(text), "%+.1f", static_cast<double>(v.bend));
        canvas.text(x + 14, top + 17, text, kInfo);
      }
    }
    std::snprintf(text, sizeof(text), "%d", i + 1);
    canvas.text({x + 2, top + meterH + 2, colW - 4, 10}, text, kTextDim, Font::Small,
                Align::Center);
  }

  // Status along the bottom.
  synth::InputMonitor monitor;
  synth_.backend().readMonitor(monitor);
  const SystemStatus& st = app.status();
  std::snprintf(text, sizeof(text), "Voices %d  CPU %d%%", st.voices, st.cpuPeak);
  canvas.text(kMargin, body.bottom() - 11, text, kTextDim);
  canvas.text({kMargin, body.bottom() - 13, Canvas::kWidth - 2 * kMargin, 12},
              monitor.monoDetected ? "MONO" : "POLY", monitor.monoDetected ? kGood : kTextDim,
              Font::Small, Align::Right);
}

// ---- Sound ----

int SoundScreen::build(ListRow* rows, int* commands) const {
  const SoundState& s = synth_.sound();
  const synth::Preset& base = synth_.basePreset();
  int n = 0;
  auto add = [&](const char* label, int command) -> ListRow& {
    rows[n] = ListRow{};
    rows[n].label = label;
    commands[n] = command;
    return rows[n++];
  };

  ListRow& name = add("Preset", kNone);
  std::snprintf(name.value, sizeof(name.value), "%s%s", synth_.soundName(),
                synth_.edited() ? "*" : "");
  name.info = true;
  name.valueColor = kAccent;

  for (int i = 0; i < synth::kMacroCount; ++i) {
    const auto m = static_cast<synth::Macro>(i);
    ListRow& r = add(synth::macroName(m), kNone);
    if (!synth::macroApplies(m, base)) {
      std::snprintf(r.value, sizeof(r.value), "n/a");
      r.valueColor = kTextDim;
      r.info = true;
      continue;
    }
    synth::formatMacro(m, synth_.macro(m), r.value, sizeof(r.value));
    r.bar = static_cast<float>(synth_.macro(m)) / 100.0f;
  }

  char tag[8];
  presetTag(true, s.slot, tag, sizeof(tag));
  if (s.user) {
    ListRow& save = add("Save", kSave);
    std::snprintf(save.value, sizeof(save.value), "%s", tag);
    save.opens = true;
  }
  ListRow& saveNew = add("Save as new", kSaveNew);
  saveNew.opens = true;
  if (synth_.edited()) add("Revert", kRevert).opens = true;
  if (s.user) {
    ListRow& del = add("Delete", kDelete);
    std::snprintf(del.value, sizeof(del.value), "%s", tag);
    del.valueColor = kBad;
    del.opens = true;
  }
  add("Import from SD card", kImport).opens = true;
  add("Export to SD card", kExport).opens = true;
  return n;
}

bool SoundScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kMaxRows];
  int commands[kMaxRows];
  const int n = build(rows, commands);
  settleSelection(rows, n, selected_);
  if (moveSelection(key, rows, n, selected_)) return true;

  const bool isMacro = selected_ >= 1 && selected_ <= synth::kMacroCount;
  const int direction = directionOf(key);
  if (isMacro && direction != 0) {
    const auto m = static_cast<synth::Macro>(selected_ - 1);
    synth_.setMacro(m, synth_.macro(m) + direction * (key.big ? 10 : 1));
    return true;
  }
  if (key.action != Action::Enter) return false;

  const SoundState& s = synth_.sound();
  char text[40];
  switch (commands[selected_]) {
    case kSave:
      synth_.saveUser(s.slot, synth_.soundName());
      app.toast("Saved");
      break;
    case kSaveNew:
      if (synth_.userCount() >= kUserPresets) {
        app.toast("All 16 user slots are used");
      } else {
        app.editText("Save as", synth_.soundName(), this, kSaveNew);
      }
      break;
    case kRevert:
      synth_.revert();
      app.toast("Reverted");
      break;
    case kDelete:
      std::snprintf(text, sizeof(text), "Delete U%02d %s?", s.slot + 1, synth_.soundName());
      app.confirm(text, this, kDelete);
      break;
    case kImport:
      sdList_.refresh();
      app.push(&sdList_);
      break;
    case kExport:
      app.editText("Export as", synth_.soundName(), this, kExport, kPresetNameLength);
      break;
    default:
      break;
  }
  return true;
}

void SoundScreen::onText(int id, const char* text, App& app) {
  if (id == kExport) {
    if (cleanProjectName(text, pendingName_, sizeof(pendingName_)) == 0) {
      app.toast("Needs a name");
      return;
    }
    if (synth_.backend().sdPresetSize(pendingName_) >= 0) {
      char question[48];
      std::snprintf(question, sizeof(question), "Replace %s on the SD card?", pendingName_);
      app.confirm(question, this, kExport);
      return;
    }
    onConfirm(kExport, app);
    return;
  }
  if (id != kSaveNew) return;
  const int slot = synth_.saveUser(-1, text);
  char message[32];
  if (slot < 0) {
    std::snprintf(message, sizeof(message), "All 16 user slots are used");
  } else {
    std::snprintf(message, sizeof(message), "Saved as U%02d", slot + 1);
  }
  app.toast(message);
}

void SoundScreen::onConfirm(int id, App& app) {
  if (id == kExport) {
    const GuitarSynth::SdResult result = synth_.exportSd(pendingName_);
    if (result == GuitarSynth::SdResult::Ok) {
      char text[48];
      std::snprintf(text, sizeof(text), "Exported %s", pendingName_);
      app.toast(text);
    } else {
      toastSdResult(result, app);
    }
    return;
  }
  if (id != kDelete) return;
  synth_.deleteUser(synth_.sound().slot);
  app.toast("Deleted");
}

void SoundScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  ListRow rows[kMaxRows];
  int commands[kMaxRows];
  const int n = build(rows, commands);
  settleSelection(rows, n, selected_);
  drawList(canvas, body.inset(2), rows, n, selected_, scroll_);
}

// ---- Mod ----

namespace {

const char* const kModLabels[synth::kModParams] = {
    "LFO 1 shape",    "LFO 1 restart", "LFO 1 rate",     "LFO 2 shape",    "LFO 2 restart",
    "LFO 2 rate",     "Route 1 from",  "Route 1 to",     "Route 1 amount", "Route 2 from",
    "Route 2 to",     "Route 2 amount", "Route 3 from",  "Route 3 to",     "Route 3 amount",
    "Route 4 from",   "Route 4 to",    "Route 4 amount",
};

}  // namespace

void formatModParam(synth::Param p, float value, char* out, int size) {
  const synth::ParamInfo& info = synth::paramInfo(p);
  if (info.curve == synth::ParamCurve::Choice) {
    std::snprintf(out, static_cast<size_t>(size), "%s",
                  synth::choiceLabel(p, static_cast<int>(value)));
  } else if (info.unit[0]) {
    std::snprintf(out, static_cast<size_t>(size), value < 10.0f ? "%.2f %s" : "%.1f %s",
                  static_cast<double>(value), info.unit);
  } else {
    std::snprintf(out, static_cast<size_t>(size), "%+.2f", static_cast<double>(value));
  }
}

float stepModParam(synth::Param p, float value, int direction, bool big) {
  const synth::ParamInfo& info = synth::paramInfo(p);
  if (info.curve == synth::ParamCurve::Choice) {
    const int count = synth::choiceCount(p);
    return static_cast<float>(((static_cast<int>(value) + direction) % count + count) % count);
  }
  if (info.curve == synth::ParamCurve::Log) {
    // A semitone's ratio, or half an octave.
    return value * std::exp2(static_cast<float>(direction) / (big ? 2.0f : 12.0f));
  }
  const float step = big ? 0.1f : 0.01f;
  return std::round((value + static_cast<float>(direction) * step) * 100.0f) / 100.0f;
}

void ModScreen::build(ListRow* rows) {
  for (int i = 0; i < kRows; ++i) rows[i] = ListRow{};
  const SynthBackend::Motion m = synth_.backend().motion();
  ListRow& tilt = rows[0];
  tilt.label = "Tilt";
  ListRow& shake = rows[1];
  shake.label = "Shake";
  shake.info = true;
  if (m.present) {
    std::snprintf(tilt.value, sizeof(tilt.value), "X %+.2f  Y %+.2f",
                  static_cast<double>(m.tiltX), static_cast<double>(m.tiltY));
    tilt.opens = true;  // Enter levels it
    shake.bar = m.shake;
  } else {
    std::snprintf(tilt.value, sizeof(tilt.value), "no sensor");
    tilt.valueColor = kTextDim;
    tilt.info = true;
    shake.valueColor = kTextDim;
    std::snprintf(shake.value, sizeof(shake.value), "-");
  }
  for (int i = 0; i < synth::kModParams; ++i) {
    const auto p = static_cast<synth::Param>(synth::kFirstModParam + i);
    ListRow& r = rows[kMeterRows + i];
    r.label = kModLabels[i];
    const float value = synth_.modParam(p);
    formatModParam(p, value, r.value, sizeof(r.value));
    // A route that's off: its target and amount do nothing.
    if (i >= 6 && (i - 6) % 3 != 0) {
      const int route = (i - 6) / 3;
      if (synth_.sound().mod.route[route].source == synth::ModSource::Off) {
        r.valueColor = kTextDim;
      }
      if ((i - 6) % 3 == 2) r.bar = std::fabs(value);
    }
  }
}

bool ModScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kRows];
  build(rows);
  settleSelection(rows, kRows, selected_);
  if (moveSelection(key, rows, kRows, selected_)) return true;
  if (selected_ == 0) {
    if (key.action != Action::Enter) return false;
    synth_.backend().levelMotion();
    app.toast("Level now");
    return true;
  }
  const int direction = directionOf(key);
  if (direction == 0) return false;
  const auto p = static_cast<synth::Param>(synth::kFirstModParam + selected_ - kMeterRows);
  synth_.setModParam(p, stepModParam(p, synth_.modParam(p), direction, key.big));
  return true;
}

void ModScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  ListRow rows[kRows];
  build(rows);
  settleSelection(rows, kRows, selected_);
  drawList(canvas, body.inset(2), rows, kRows, selected_, scroll_);
}

// ---- Guitar setup ----

void GuitarSetupScreen::build(ListRow* rows) const {
  const synth::GuitarConfig& c = synth_.guitar();
  synth::InputMonitor monitor;
  synth_.backend().readMonitor(monitor);
  for (int i = 0; i < kRows; ++i) rows[i] = ListRow{};

  rows[kMode].label = "Pickup mode";
  static const char* const kModes[] = {"Auto", "Mono", "Poly"};
  std::snprintf(rows[kMode].value, sizeof(rows[kMode].value), "%s",
                kModes[static_cast<int>(c.mode)]);

  rows[kDetected].label = "  Now";
  rows[kDetected].info = true;
  std::snprintf(rows[kDetected].value, sizeof(rows[kDetected].value), "%s",
                monitor.monoDetected ? "mono" : "poly");
  rows[kDetected].valueColor = monitor.monoDetected ? kGood : kTextDim;

  rows[kBaseChannel].label = "First channel";
  std::snprintf(rows[kBaseChannel].value, sizeof(rows[kBaseChannel].value), "%d",
                c.baseChannel + 1);

  rows[kOrder].label = "String order";
  std::snprintf(rows[kOrder].value, sizeof(rows[kOrder].value), "%s",
                c.reverseStrings ? "Reversed" : "Normal");

  rows[kBend].label = "Bend range";
  std::snprintf(rows[kBend].value, sizeof(rows[kBend].value), "%d semitones",
                static_cast<int>(c.bendRangeSemis));

  rows[kGate].label = "Velocity gate";
  if (c.velocityGate == 0) {
    std::snprintf(rows[kGate].value, sizeof(rows[kGate].value), "off");
  } else {
    std::snprintf(rows[kGate].value, sizeof(rows[kGate].value), "%d", c.velocityGate);
  }

  rows[kHoldoff].label = "Hold-off";
  if (c.holdoffMs == 0) {
    std::snprintf(rows[kHoldoff].value, sizeof(rows[kHoldoff].value), "off");
  } else {
    std::snprintf(rows[kHoldoff].value, sizeof(rows[kHoldoff].value), "%d ms", c.holdoffMs);
  }

  rows[kRejected].label = "  Rejected";
  rows[kRejected].info = true;
  std::snprintf(rows[kRejected].value, sizeof(rows[kRejected].value), "%lu notes",
                static_cast<unsigned long>(monitor.rejected));
}

bool GuitarSetupScreen::onKey(const KeyAction& key, App& app) {
  (void)app;
  ListRow rows[kRows];
  build(rows);
  if (moveSelection(key, rows, kRows, selected_)) return true;
  int direction = directionOf(key);
  if (key.action == Action::Enter) direction = 1;
  if (direction == 0) return false;

  synth::GuitarConfig c = synth_.guitar();
  switch (selected_) {
    case kMode:
      c.mode = static_cast<synth::PickupMode>((static_cast<int>(c.mode) + 3 + direction) % 3);
      break;
    case kBaseChannel:
      c.baseChannel = static_cast<uint8_t>((c.baseChannel + 16 + direction) % 16);
      break;
    case kOrder:
      c.reverseStrings = !c.reverseStrings;
      break;
    case kBend:
      c.bendRangeSemis = static_cast<float>(
          std::clamp(static_cast<int>(c.bendRangeSemis) + direction * (key.big ? 12 : 1), 1, 48));
      break;
    case kGate:
      c.velocityGate = static_cast<uint8_t>(
          std::clamp(c.velocityGate + direction * (key.big ? 10 : 1), 0, 127));
      break;
    case kHoldoff:
      c.holdoffMs = static_cast<uint16_t>(
          std::clamp(c.holdoffMs + direction * (key.big ? 5 : 1), 0, 100));
      break;
    default:
      return true;
  }
  synth_.setGuitar(c);
  return true;
}

void GuitarSetupScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  ListRow rows[kRows];
  build(rows);
  drawList(canvas, body.inset(2), rows, kRows, selected_, scroll_);
}

// ---- MIDI learn ----

void LearnScreen::build(ListRow* rows, uint32_t nowMs) const {
  for (int i = 0; i < kRows; ++i) rows[i] = ListRow{};
  rows[0].label = "Program change";
  std::snprintf(rows[0].value, sizeof(rows[0].value), "%s",
                synth_.programChange() ? "picks preset" : "off");
  for (int i = 0; i < synth::kMacroCount; ++i) {
    const auto m = static_cast<synth::Macro>(i);
    ListRow& r = rows[1 + i];
    r.label = synth::macroName(m);
    if (synth_.learning() && synth_.learnTarget() == m) {
      std::snprintf(r.value, sizeof(r.value), "move a control");
      r.valueColor = (nowMs / 400) % 2 ? kAccent : kWarn;
      continue;
    }
    const LearnBinding* b = synth_.bindingFor(m);
    if (!b) {
      std::snprintf(r.value, sizeof(r.value), "-");
      r.valueColor = kTextDim;
    } else if (b->channel == kAnyChannel) {
      std::snprintf(r.value, sizeof(r.value), "CC%d", b->cc);
    } else {
      std::snprintf(r.value, sizeof(r.value), "CC%d ch%d", b->cc, b->channel + 1);
    }
  }
}

bool LearnScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kRows];
  build(rows, app.now());
  if (moveSelection(key, rows, kRows, selected_)) {
    synth_.cancelLearn();
    return true;
  }
  if (selected_ == 0) {
    if (key.action == Action::Enter || directionOf(key) != 0) {
      synth_.setProgramChange(!synth_.programChange());
      return true;
    }
    return false;
  }
  const auto m = static_cast<synth::Macro>(selected_ - 1);
  if (key.action == Action::Enter) {
    if (synth_.learning() && synth_.learnTarget() == m) {
      synth_.cancelLearn();
    } else {
      synth_.armLearn(m);
    }
    return true;
  }
  if (key.action == Action::Back) {
    if (key.ch == kKeyDelete) {
      synth_.clearBinding(m);
      return true;
    }
    if (synth_.learning()) {
      synth_.cancelLearn();
      return true;
    }
  }
  return false;
}

void LearnScreen::onHide(App& app) {
  (void)app;
  synth_.cancelLearn();
}

void LearnScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  ListRow rows[kRows];
  build(rows, app.now());
  const Rect list{body.x + 2, body.y + 2, body.w - 4, body.h - 16};
  drawList(canvas, list, rows, kRows, selected_, scroll_);
  canvas.hline(kMargin, body.bottom() - 13, body.w - 2 * kMargin, kLine);
  canvas.text({body.x, body.bottom() - 12, body.w, 11}, "Enter: learn   Del: clear", kTextDim,
              Font::Small, Align::Center);
}

// ---- Monitor ----

void MonitorScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  synth::InputMonitor monitor;
  synth_.backend().readMonitor(monitor);
  char text[40];

  canvas.text(kMargin, body.y + 2, monitor.monoDetected ? "MONO" : "POLY",
              monitor.monoDetected ? kGood : kTextDim);
  std::snprintf(text, sizeof(text), "%lu events  %lu rejected",
                static_cast<unsigned long>(synth_.logTotal()),
                static_cast<unsigned long>(monitor.rejected));
  canvas.text({kMargin, body.y + 1, Canvas::kWidth - 2 * kMargin, 10}, text, kTextDim,
              Font::Small, Align::Right);
  canvas.hline(kMargin, body.y + 12, Canvas::kWidth - 2 * kMargin, kLine);

  // The log, newest at the top.
  const int logX = kMargin;
  const int logW = 150;
  const int rowH = 10;
  const int rows = (body.h - 16) / rowH;
  if (synth_.logCount() == 0) {
    canvas.text(logX, body.y + 18, "Waiting for MIDI", kTextDim);
  }
  for (int i = 0; i < rows && i < synth_.logCount(); ++i) {
    const LoggedEvent& entry = synth_.logEntry(i);
    const int y = body.y + 16 + i * rowH;
    canvas.text(logX, y, entry.source == MidiSource::Usb ? "U" : "D", kTextDim);
    describeEvent(entry.event, text, sizeof(text));
    canvas.text(logX + 10, y, text, i == 0 ? kWhite : kText, Font::Small, logW - 10);
  }

  // What each channel last played.
  const int gridX = logX + logW + 6;
  canvas.vline(gridX - 4, body.y + 15, body.h - 17, kLine);
  const int cellW = (Canvas::kWidth - kMargin - gridX) / 2;
  for (int ch = 0; ch < 16; ++ch) {
    const int x = gridX + (ch / 8) * cellW;
    const int y = body.y + 16 + (ch % 8) * 12;
    const bool seen = monitor.noteOns[ch] > 0;
    char note[6] = "-";
    if (seen) noteName(monitor.lastNote[ch], note, sizeof(note));
    std::snprintf(text, sizeof(text), "%2d", ch + 1);
    canvas.text(x, y, text, kTextDim);
    canvas.text(x + 15, y, note, seen ? kText : kLine);
  }
}

// ---- Keys ----

void KeysScreen::releaseAll() {
  if (!heldInit_) return;
  for (int16_t& note : held_) {
    if (note >= 0) synth_.backend().playNote(static_cast<uint8_t>(note), false);
    note = -1;
  }
}

bool KeysScreen::onKey(const KeyAction& key, App& app) {
  (void)app;
  if (!heldInit_) {
    for (int16_t& note : held_) note = -1;
    heldInit_ = true;
  }
  if (key.action == Action::Inc || key.action == Action::Dec) {
    if (key.pressed) octave_ = std::clamp(octave_ + (key.action == Action::Inc ? 1 : -1), 1, 7);
    return true;
  }
  if (key.action != Action::Char || key.fn) return false;
  const char* at = std::strchr(kPianoKeys, key.ch);
  if (!at || key.ch == '\0') return false;
  const int index = static_cast<int>(at - kPianoKeys);
  if (key.pressed) {
    if (held_[index] >= 0) return true;  // key repeat
    const int note = (octave_ + 1) * 12 + index;
    if (note > 127) return true;
    held_[index] = static_cast<int16_t>(note);
    synth_.backend().playNote(static_cast<uint8_t>(note), true);
  } else if (held_[index] >= 0) {
    // Releases the note the key started, even if the octave has changed since.
    synth_.backend().playNote(static_cast<uint8_t>(held_[index]), false);
    held_[index] = -1;
  }
  return true;
}

void KeysScreen::onHide(App& app) {
  (void)app;
  releaseAll();
}

void KeysScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  char text[40];
  std::snprintf(text, sizeof(text), "Octave %d", octave_);
  canvas.text(kMargin, body.y + 3, text, kText, Font::Medium);
  canvas.text({kMargin, body.y + 4, Canvas::kWidth - 2 * kMargin, 12}, "- = octave",
              kTextDim, Font::Small, Align::Right);
  canvas.text({kMargin, body.y + 15, Canvas::kWidth - 2 * kMargin, 12}, synth_.soundName(),
              kAccent, Font::Small, Align::Right);

  // Ten white keys, C to the E above, with the black keys over them.
  static const bool kIsBlack[12] = {false, true, false, true, false, false,
                                  true,  false, true, false, true, false};
  const int whiteW = 22;
  const int whiteH = 62;
  const int blackW = 14;
  const int blackH = 38;
  const int left = (Canvas::kWidth - 10 * whiteW) / 2;
  const int top = body.y + 34;
  auto held = [&](int index) { return heldInit_ && held_[index] >= 0; };

  int white = 0;
  for (int i = 0; i < kKeys; ++i) {
    if (kIsBlack[i % 12]) continue;
    const Rect key{left + white * whiteW, top, whiteW - 1, whiteH};
    canvas.fillRect(key, held(i) ? kAccent : kText);
    const char label[2] = {kPianoKeys[i], '\0'};
    canvas.text({key.x, key.bottom() - 12, key.w, 10}, label, held(i) ? kBlack : kTextDim,
                Font::Small, Align::Center);
    ++white;
  }
  white = 0;
  for (int i = 0; i < kKeys; ++i) {
    if (!kIsBlack[i % 12]) {
      ++white;
      continue;
    }
    const Rect key{left + white * whiteW - blackW / 2, top, blackW, blackH};
    canvas.fillRect(key, held(i) ? kAccent : kBlack);
    const char label[2] = {kPianoKeys[i], '\0'};
    canvas.text({key.x, key.bottom() - 12, key.w, 10}, label, held(i) ? kBlack : kTextDim,
                Font::Small, Align::Center);
  }
}

// ---- Presets on the SD card ----

void toastSdResult(GuitarSynth::SdResult result, App& app) {
  switch (result) {
    case GuitarSynth::SdResult::Ok: break;
    case GuitarSynth::SdResult::NoCard: app.toast("No SD card", 2500); break;
    case GuitarSynth::SdResult::Unreadable: app.toast("Not a preset file", 2500); break;
    case GuitarSynth::SdResult::Full: app.toast("All 16 user slots are used", 2500); break;
    case GuitarSynth::SdResult::NoMemory: app.toast("Out of memory", 2500); break;
    case GuitarSynth::SdResult::WriteFailed: app.toast("Couldn't write it", 2500); break;
  }
}

void SdPresetListScreen::refresh() {
  count_ = synth_.backend().listSdPresets(names_, kMax);
  selected_ = 0;
  scroll_ = 0;
}

bool SdPresetListScreen::onKey(const KeyAction& key, App& app) {
  if (count_ <= 0) return false;
  if (key.action == Action::Up || key.action == Action::Down) {
    selected_ = std::clamp(selected_ + (key.action == Action::Up ? -1 : 1), 0, count_ - 1);
    return true;
  }
  if (key.action != Action::Enter) return false;
  int slot = -1;
  const GuitarSynth::SdResult result = synth_.importSd(names_[selected_].text, &slot);
  if (result != GuitarSynth::SdResult::Ok) {
    toastSdResult(result, app);
    return true;
  }
  synth_.selectUser(slot);
  char text[40];
  std::snprintf(text, sizeof(text), "Imported as U%02d", slot + 1);
  app.toast(text);
  app.pop();
  return true;
}

void SdPresetListScreen::draw(Canvas& canvas, const Rect& body, App&) {
  if (count_ <= 0) {
    canvas.text({body.x, body.y + 30, body.w, 12},
                count_ < 0 ? "No SD card" : "No presets in baymud/presets", kTextDim,
                Font::Small, Align::Center);
    return;
  }
  ListRow rows[kMax];
  for (int i = 0; i < count_; ++i) {
    rows[i] = ListRow{};
    rows[i].label = names_[i].text;
    rows[i].opens = true;
    for (int u = 0; u < kUserPresets; ++u) {
      const UserPreset& user = synth_.user(u);
      if (user.used && strcasecmp(user.name, names_[i].text) == 0) {
        presetTag(true, u, rows[i].value, sizeof(rows[i].value));
        rows[i].valueColor = kTextDim;
      }
    }
  }
  drawList(canvas, body.inset(2), rows, count_, selected_, scroll_);
}

}  // namespace ui
