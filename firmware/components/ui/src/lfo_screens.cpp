#include "ui/lfo_screens.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

#include "ui/app.h"
#include "ui/device_store.h"
#include "ui/profiles.h"
#include "ui/theme.h"

namespace ui {
namespace {

constexpr int kPerPage = 8;

int directionOf(const KeyAction& key) {
  switch (key.action) {
    case Action::Inc:
    case Action::Right: return 1;
    case Action::Dec:
    case Action::Left: return -1;
    default: return 0;
  }
}

int wrap(int value, int count) { return ((value % count) + count) % count; }

const char* sourceTag(seq::ModSource source) {
  switch (source) {
    case seq::ModSource::Lfo: return "LFO";
    case seq::ModSource::Envelope: return "ENV";
    default: return "--";
  }
}

uint8_t sourceColor(seq::ModSource source) {
  switch (source) {
    case seq::ModSource::Lfo: return kAccent;
    case seq::ModSource::Envelope: return kInfo;
    default: return kLine;
  }
}

void formatBpm(uint32_t hundredths, char* out, size_t size) {
  std::snprintf(out, size, "%lu.%lu BPM", static_cast<unsigned long>(hundredths / 100),
                static_cast<unsigned long>(hundredths % 100 / 10));
}

void drawTransport(Canvas& canvas, const Rect& body, LfoMode& lfo) {
  char text[24];
  const bool playing = lfo.playing();
  const Rect badge{kMargin, body.y + 2, 34, 11};
  canvas.fillRect(badge, playing ? kGood : kPanelHi);
  canvas.text(badge, playing ? "PLAY" : "STOP", playing ? kBlack : kTextDim, Font::Small,
              Align::Center);
  const uint8_t in = lfo.settings().inputChannel;
  if (in == 0xFF) {
    std::snprintf(text, sizeof(text), "notes: any");
  } else {
    std::snprintf(text, sizeof(text), "notes: ch%d", in + 1);
  }
  canvas.text(badge.right() + 6, body.y + 4, text, kTextDim);
  if (lfo.project().externalClock) {
    std::snprintf(text, sizeof(text), "EXT CLOCK");
  } else {
    formatBpm(lfo.project().bpmHundredths, text, sizeof(text));
  }
  canvas.text({kMargin, body.y + 2, Canvas::kWidth - 2 * kMargin, 11}, text, kText,
              Font::Small, Align::Right);
}

}  // namespace

// ---- Slots ----

bool LfoSlotsScreen::onKey(const KeyAction& key, App& app) {
  switch (key.action) {
    case Action::Up: lfo_.setSlot(wrap(lfo_.slot() - 1, kLfoSlots)); return true;
    case Action::Down: lfo_.setSlot(wrap(lfo_.slot() + 1, kLfoSlots)); return true;
    case Action::Left:
    case Action::Right:
      lfo_.setSlot(wrap(lfo_.slot() + kPerPage, kLfoSlots));
      return true;
    case Action::Inc:
    case Action::Dec:
      lfo_.setBpm(static_cast<int>(lfo_.project().bpmHundredths) +
                  (key.action == Action::Inc ? 1 : -1) * (key.big ? 1000 : 100));
      return true;
    case Action::Enter: app.setPage(1); return true;
    case Action::Back:
      if (key.ch != kKeyDelete) return false;
      {
        LfoMode::Lock lock(lfo_);
        lfo_.mod(lfo_.slot()).source = seq::ModSource::Off;
        lfo_.edited();
      }
      return true;
    case Action::Char:
      if (!key.pressed) return false;
      if (key.ch == ' ') {
        lfo_.togglePlay();
      } else if (key.ch == 't') {
        lfo_.tap();
      } else if (key.ch == 'l') {
        picker_.openSetups(app);
      } else {
        return false;
      }
      return true;
    default: return false;
  }
}

void LfoSlotsScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  LfoMode::Lock lock(lfo_);
  drawTransport(canvas, body, lfo_);
  char text[24];
  const int first = (lfo_.slot() / kPerPage) * kPerPage;
  const int top = body.y + 16;
  const int rowH = 13;
  for (int i = 0; i < kPerPage; ++i) {
    const int s = first + i;
    const seq::CcMod& m = lfo_.mod(s);
    const int y = top + i * rowH;
    const bool selected = s == lfo_.slot();
    const bool off = m.source == seq::ModSource::Off;
    if (selected) {
      canvas.fillRect(0, y - 1, Canvas::kWidth, rowH, kPanel);
      canvas.fillRect(0, y - 1, 2, rowH, kAccent);
    }
    std::snprintf(text, sizeof(text), "%2d", s + 1);
    canvas.text(kMargin, y + 2, text, selected ? kAccent : kTextDim);
    canvas.text(kMargin + 16, y + 2, sourceTag(m.source), sourceColor(m.source));
    formatCc(lfo_.profile(s), m.cc, text, sizeof(text));
    canvas.text(kMargin + 38, y + 2, text, off ? kLine : kText, Font::Small, 82);
    std::snprintf(text, sizeof(text), "ch%d", (m.channel < 0 ? 0 : m.channel) + 1);
    canvas.text(kMargin + 124, y + 2, text, off ? kLine : kTextDim);

    if (!off && lfo_.blocked(s)) {
      // An Action on the slot's device: nothing goes out.
      canvas.text({kMargin + 152, y + 2, Canvas::kWidth - 2 * kMargin - 152, 8}, "blocked", kBad,
                  Font::Small, Align::Right);
      continue;
    }
    const Rect bar{kMargin + 152, y + 3, 56, 5};
    const int v = off ? -1 : lfo_.value(s);
    canvas.fillRect(bar, kPanelHi);
    // The range it moves over, then where it is now.
    const int lo = std::min(m.low, m.high);
    const int hi = std::max(m.low, m.high);
    if (!off) {
      canvas.fillRect(bar.x + bar.w * lo / 127, bar.y + 2, std::max(1, bar.w * (hi - lo) / 127),
                      1, kLine);
    }
    if (v >= 0) {
      canvas.fillRect(bar.x, bar.y, bar.w * v / 127, bar.h, sourceColor(m.source));
      std::snprintf(text, sizeof(text), "%d", v);
      canvas.text({bar.right(), y + 2, Canvas::kWidth - kMargin - bar.right(), 8}, text, kText,
                  Font::Small, Align::Right);
    }
  }
}

// ---- Edit ----

int LfoEditScreen::build(ListRow* rows, int* ids) {
  static const char* const kShapes[] = {"Sine", "Triangle", "Ramp",      "Saw",
                                        "Square", "S&H",    "Smooth rnd"};
  static const char* const kTriggers[] = {"Every note", "Legato", "Each bar"};
  static const char* const kSources[] = {"Off", "LFO", "Envelope"};
  const int s = lfo_.slot();
  const seq::CcMod& m = lfo_.mod(s);
  int n = 0;
  auto add = [&](int id, const char* label) -> ListRow& {
    rows[n] = ListRow{};
    rows[n].label = label;
    ids[n] = id;
    return rows[n++];
  };
  auto fmt = [](ListRow& r, const char* format, int v) {
    std::snprintf(r.value, sizeof(r.value), format, v);
  };

  ListRow& slot = add(kSlot, "Slot");
  fmt(slot, "%d", s + 1);
  slot.valueColor = kAccent;
  const DeviceMap* map = lfo_.deviceMap(lfo_.profile(s));
  const DeviceCc* entry = map ? map->find(m.cc) : nullptr;
  // "96 Large hall" for a CC whose values have names.
  auto valueText = [&](ListRow& r, int v) {
    const char* label = entry ? map->label(*entry, v) : nullptr;
    if (label) {
      std::snprintf(r.value, sizeof(r.value), "%d %s", v, label);
    } else {
      fmt(r, "%d", v);
    }
  };
  ListRow& value = add(kValue, "  Now");
  value.info = true;
  const int v = m.source == seq::ModSource::Off ? -1 : lfo_.value(s);
  if (lfo_.blocked(s) && m.source != seq::ModSource::Off) {
    std::snprintf(value.value, sizeof(value.value), "blocked");
    value.valueColor = kBad;
  } else if (v >= 0) {
    valueText(value, v);
    value.bar = static_cast<float>(v) / 127.0f;
  } else {
    std::snprintf(value.value, sizeof(value.value), "-");
    value.valueColor = kTextDim;
  }
  std::snprintf(add(kSource, "Source").value, sizeof(rows[0].value), "%s",
                kSources[static_cast<int>(m.source)]);
  ListRow& device = add(kSynth, "Device");
  std::snprintf(device.value, sizeof(device.value), "%s", profiles().at(lfo_.profile(s)).name);
  device.opens = true;
  fmt(add(kChannel, "Channel"), "%d", (m.channel < 0 ? 0 : m.channel) + 1);
  ListRow& cc = add(kCc, "CC");
  formatCc(lfo_.profile(s), m.cc, cc.value, sizeof(cc.value));
  cc.opens = map != nullptr;
  if (lfo_.blocked(s)) {
    std::snprintf(cc.value, sizeof(cc.value), "CC%d blocked", m.cc);
    cc.valueColor = kBad;
  } else if (entry && entry->kind != CcKind::Continuous) {
    const size_t used = std::strlen(cc.value);
    std::snprintf(cc.value + used, sizeof(cc.value) - used, " %s", ccKindTag(entry->kind));
  }
  valueText(add(kLow, "Low"), m.low);
  valueText(add(kHigh, "High"), m.high);

  if (m.source == seq::ModSource::Lfo) {
    std::snprintf(add(kShape, "Shape").value, sizeof(rows[0].value), "%s",
                  kShapes[static_cast<int>(m.lfo.shape)]);
    formatTicks(m.lfo.periodTicks, add(kPeriod, "Period").value, sizeof(rows[0].value));
    fmt(add(kPhase, "Phase"), "%d%%", m.lfo.phase);
    std::snprintf(add(kRetrigger, "Restart on note").value, sizeof(rows[0].value), "%s",
                  m.lfo.retrigger ? "Yes" : "No");
  } else if (m.source == seq::ModSource::Envelope) {
    std::snprintf(add(kTrigger, "Trigger").value, sizeof(rows[0].value), "%s",
                  kTriggers[static_cast<int>(m.env.trigger)]);
    std::snprintf(add(kOneShot, "One shot").value, sizeof(rows[0].value), "%s",
                  m.env.oneShot ? "Yes" : "No");
    formatTicks(m.env.attackTicks, add(kAttack, "Attack").value, sizeof(rows[0].value));
    formatTicks(m.env.decayTicks, add(kDecay, "Decay").value, sizeof(rows[0].value));
    fmt(add(kSustain, "Sustain"), "%d%%", m.env.sustain);
    formatTicks(m.env.releaseTicks, add(kRelease, "Release").value, sizeof(rows[0].value));
  }
  return n;
}

void LfoEditScreen::change(int id, int d, bool big) {
  const int s = lfo_.slot();
  seq::CcMod& m = lfo_.mod(s);
  auto step = [&](int v, int small, int large, int lo, int hi) {
    return std::clamp(v + d * (big ? large : small), lo, hi);
  };
  switch (id) {
    case kSlot: lfo_.setSlot(wrap(s + d, kLfoSlots)); return;
    case kSource: m.source = static_cast<seq::ModSource>(wrap(static_cast<int>(m.source) + d, 3)); break;
    case kSynth: lfo_.setProfile(s, wrap(lfo_.profile(s) + d, profiles().count())); return;
    case kChannel: m.channel = static_cast<int8_t>(wrap((m.channel < 0 ? 0 : m.channel) + d, 16)); break;
    case kCc:
      if (const DeviceMap* map = lfo_.deviceMap(lfo_.profile(s))) {
        // Through the chart's CCs, skipping Actions.
        int cc = m.cc;
        for (int i = 0; i < (big ? 10 : 1); ++i) cc = map->nextCc(cc, d);
        lfo_.setCc(s, static_cast<uint8_t>(cc));
      } else {
        lfo_.setCc(s, static_cast<uint8_t>(step(m.cc, 1, 10, 0, 127)));
      }
      return;
    case kLow: m.low = static_cast<uint8_t>(step(m.low, 1, 10, 0, 127)); break;
    case kHigh: m.high = static_cast<uint8_t>(step(m.high, 1, 10, 0, 127)); break;
    case kShape: m.lfo.shape = static_cast<seq::LfoShape>(wrap(static_cast<int>(m.lfo.shape) + d, 7)); break;
    case kPeriod: m.lfo.periodTicks = static_cast<uint16_t>(nextLfoPeriod(m.lfo.periodTicks, d)); break;
    case kPhase: m.lfo.phase = static_cast<uint8_t>(step(m.lfo.phase, 5, 25, 0, 95)); break;
    case kRetrigger: m.lfo.retrigger = !m.lfo.retrigger; break;
    case kTrigger: m.env.trigger = static_cast<seq::EnvTrigger>(wrap(static_cast<int>(m.env.trigger) + d, 3)); break;
    case kOneShot: m.env.oneShot = !m.env.oneShot; break;
    case kAttack: m.env.attackTicks = static_cast<uint16_t>(nextEnvTime(m.env.attackTicks, d)); break;
    case kDecay: m.env.decayTicks = static_cast<uint16_t>(nextEnvTime(m.env.decayTicks, d)); break;
    case kSustain: m.env.sustain = static_cast<uint8_t>(step(m.env.sustain, 5, 25, 0, 100)); break;
    case kRelease: m.env.releaseTicks = static_cast<uint16_t>(nextEnvTime(m.env.releaseTicks, d)); break;
    default: return;
  }
  lfo_.edited();
}

bool LfoEditScreen::onKey(const KeyAction& key, App& app) {
  LfoMode::Lock lock(lfo_);
  ListRow rows[kRowCount];
  int ids[kRowCount];
  const int n = build(rows, ids);
  selected_ = std::min(selected_, n - 1);
  if (moveSelection(key, rows, n, selected_)) return true;
  if (key.action == Action::Char && key.ch == ' ') {
    lfo_.togglePlay();
    return true;
  }
  int d = directionOf(key);
  if (key.action == Action::Enter) {
    if (ids[selected_] == kSynth) {
      picker_.openDevices(app);
      return true;
    }
    if (ids[selected_] == kCc && lfo_.deviceMap(lfo_.profile(lfo_.slot()))) {
      picker_.openCcs(app);
      return true;
    }
    d = 1;
  }
  if (d == 0) return false;
  change(ids[selected_], d, key.big);
  return true;
}

void LfoEditScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  LfoMode::Lock lock(lfo_);
  ListRow rows[kRowCount];
  int ids[kRowCount];
  const int n = build(rows, ids);
  selected_ = std::min(selected_, n - 1);
  drawList(canvas, body.inset(2), rows, n, selected_, scroll_);
}

// ---- Scope ----

bool LfoScopeScreen::onKey(const KeyAction& key, App& app) {
  (void)app;
  switch (key.action) {
    case Action::Up:
    case Action::Left: lfo_.setSlot(wrap(lfo_.slot() - 1, kLfoSlots)); return true;
    case Action::Down:
    case Action::Right: lfo_.setSlot(wrap(lfo_.slot() + 1, kLfoSlots)); return true;
    case Action::Char:
      if (key.pressed && key.ch == ' ') {
        lfo_.togglePlay();
        return true;
      }
      return false;
    default: return false;
  }
}

void LfoScopeScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  LfoMode::Lock lock(lfo_);
  const int s = lfo_.slot();
  const seq::CcMod& m = lfo_.mod(s);
  char text[32];
  char cc[24];
  formatCc(lfo_.profile(s), m.cc, cc, sizeof(cc));
  std::snprintf(text, sizeof(text), "%d %s %s", s + 1, sourceTag(m.source), cc);
  canvas.text(kMargin, body.y + 3, text, sourceColor(m.source) == kLine ? kTextDim : kText);
  const int now = m.source == seq::ModSource::Off ? -1 : lfo_.value(s);
  if (now >= 0) {
    std::snprintf(text, sizeof(text), "%d", now);
    canvas.text({kMargin, body.y + 1, Canvas::kWidth - 2 * kMargin, 12}, text, kWhite,
                Font::Medium, Align::Right);
  }

  const Rect plot{kMargin, body.y + 17, Canvas::kWidth - 2 * kMargin, body.h - 20};
  canvas.fillRect(plot, kBg);
  canvas.rect(plot, kLine);
  for (int v : {32, 64, 96}) {
    const int y = plot.bottom() - 2 - (plot.h - 4) * v / 127;
    for (int x = plot.x + 2; x < plot.right() - 2; x += 4) canvas.pixel(x, y, kLine);
  }
  if (m.source == seq::ModSource::Off) {
    canvas.text(plot, "Slot is off", kTextDim, Font::Small, Align::Center);
    return;
  }
  // Newest on the right.
  const uint8_t color = sourceColor(m.source);
  int lastX = -1;
  int lastY = 0;
  for (int age = 0; age < kLfoHistory; ++age) {
    const int v = lfo_.history(s, age);
    if (v < 0) {
      lastX = -1;
      continue;
    }
    const int x = plot.right() - 3 - age * (plot.w - 6) / (kLfoHistory - 1);
    const int y = plot.bottom() - 2 - (plot.h - 4) * v / 127;
    if (lastX >= 0) {
      canvas.line(lastX, lastY, x, y, color);
      canvas.line(lastX, lastY + 1, x, y + 1, color);
    }
    lastX = x;
    lastY = y;
  }
}

// ---- Clock ----

void LfoClockScreen::build(ListRow* rows) {
  static const char* const kLabels[kRows] = {"Tempo", "Clock",       "Transport",     "Send clock",
                                             "CC rate", "Notes from", "Reset all slots"};
  for (int i = 0; i < kRows; ++i) {
    rows[i] = ListRow{};
    rows[i].label = kLabels[i];
  }
  const seq::Project& p = lfo_.project();
  const LfoSettings& st = lfo_.settings();
  formatBpm(p.bpmHundredths, rows[kTempo].value, sizeof(rows[kTempo].value));
  if (p.externalClock) rows[kTempo].valueColor = kTextDim;
  std::snprintf(rows[kClock].value, sizeof(rows[kClock].value), "%s",
                p.externalClock ? "External" : "Internal");
  std::snprintf(rows[kTransport].value, sizeof(rows[kTransport].value), "%s",
                lfo_.playing() ? "Running" : "Stopped");
  rows[kTransport].valueColor = lfo_.playing() ? kGood : kWarn;
  std::snprintf(rows[kSendClock].value, sizeof(rows[kSendClock].value), "%s",
                st.sendClock ? "Yes" : "No");
  if (p.externalClock) rows[kSendClock].valueColor = kTextDim;
  std::snprintf(rows[kRate].value, sizeof(rows[kRate].value), "%s",
                st.fastOutput ? "Fast, USB only" : "Normal");
  if (st.inputChannel == 0xFF) {
    std::snprintf(rows[kInput].value, sizeof(rows[kInput].value), "Any channel");
  } else {
    std::snprintf(rows[kInput].value, sizeof(rows[kInput].value), "Channel %d",
                  st.inputChannel + 1);
  }
  rows[kReset].opens = true;
}

bool LfoClockScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kRows];
  {
    LfoMode::Lock lock(lfo_);
    build(rows);
  }
  if (moveSelection(key, rows, kRows, selected_)) return true;
  if (key.action == Action::Char && key.pressed && key.ch == 't') {
    lfo_.tap();
    return true;
  }
  int d = directionOf(key);
  const bool enter = key.action == Action::Enter;
  if (enter) d = 1;
  if (d == 0) return false;
  const LfoSettings& st = lfo_.settings();
  switch (selected_) {
    case kTempo:
      if (!enter) {
        lfo_.setBpm(static_cast<int>(lfo_.project().bpmHundredths) + d * (key.big ? 1000 : 100));
      }
      break;
    case kClock: lfo_.setExternalClock(!lfo_.project().externalClock); break;
    case kTransport: lfo_.togglePlay(); break;
    case kSendClock: lfo_.setSendClock(!st.sendClock); break;
    case kRate: lfo_.setFastOutput(!st.fastOutput); break;
    case kInput: {
      // Any, then channels 1 to 16.
      const int index = st.inputChannel == 0xFF ? 0 : st.inputChannel + 1;
      const int next = wrap(index + d, 17);
      lfo_.setInputChannel(next == 0 ? 0xFF : static_cast<uint8_t>(next - 1));
      break;
    }
    case kReset:
      if (enter) app.confirm("Reset all 16 slots?", this, kReset);
      break;
    default: break;
  }
  return true;
}

void LfoClockScreen::onConfirm(int id, App& app) {
  if (id != kReset) return;
  lfo_.resetSlots();
  app.toast("All slots reset");
}

void LfoClockScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  ListRow rows[kRows];
  {
    LfoMode::Lock lock(lfo_);
    build(rows);
  }
  drawList(canvas, body.inset(2), rows, kRows, selected_, scroll_);
}

// ---- Picker ----

void LfoPickerScreen::show(App& app) {
  scroll_ = 0;
  if (count_ > 0 && items_[selected_] < 0) move(1);
  if (app.top() != this) app.push(this);
}

void LfoPickerScreen::openDevices(App& app) {
  kind_ = Kind::Device;
  std::snprintf(title_, sizeof(title_), "Device for slot %d", lfo_.slot() + 1);
  count_ = 0;
  selected_ = 0;
  for (int p = 0; p < profiles().count() && count_ < kMaxItems; ++p) {
    if (p == lfo_.profile(lfo_.slot())) selected_ = count_;
    items_[count_++] = static_cast<int16_t>(p);
  }
  show(app);
}

void LfoPickerScreen::openCcs(App& app) {
  const int slot = lfo_.slot();
  profile_ = lfo_.profile(slot);
  const DeviceMap* map = lfo_.deviceMap(profile_);
  if (!map) {
    app.toast("No chart for this device");
    return;
  }
  kind_ = Kind::Cc;
  std::snprintf(title_, sizeof(title_), "%s", map->device()[0] ? map->device()
                                                                : profiles().at(profile_).name);
  count_ = 0;
  selected_ = 0;
  const uint8_t current = lfo_.mod(slot).cc;
  // Section by section, in the order the chart first names them. Actions aren't offered.
  for (int section = 0; section < map->sectionCount(); ++section) {
    bool header = false;
    for (int i = 0; i < map->count() && count_ < kMaxItems; ++i) {
      const DeviceCc& e = map->at(i);
      if (e.section != section || e.kind == CcKind::Action) continue;
      if (!header && count_ < kMaxItems - 1) {
        items_[count_++] = static_cast<int16_t>(-1 - section);
        header = true;
      }
      if (e.cc == current && selected_ == 0) selected_ = count_;
      items_[count_++] = static_cast<int16_t>(i);
    }
  }
  if (count_ == 0) {
    app.toast("Nothing on this chart to modulate");
    return;
  }
  show(app);
}

bool LfoPickerScreen::listSetups(int profile, App& app) {
  const int device = profiles().device(profile);
  const DeviceMap* map = lfo_.deviceMap(profile);
  DeviceStore* store = lfo_.deviceStore();
  if (!setups_) setups_.reset(new (std::nothrow) SetupFile);
  if (!map || !store || !setups_ || !store->readSetups(device, *map, *setups_) ||
      setups_->count == 0) {
    char text[48];
    std::snprintf(text, sizeof(text), "No setups for %s", profiles().at(profile).name);
    app.toast(text);
    return false;
  }
  kind_ = Kind::Setup;
  profile_ = profile;
  std::snprintf(title_, sizeof(title_), "%s", profiles().at(profile).name);
  count_ = 0;
  selected_ = 0;
  for (int i = 0; i < setups_->count; ++i) items_[count_++] = static_cast<int16_t>(i);
  return true;
}

void LfoPickerScreen::openSetups(App& app) {
  const int profile = lfo_.profile(lfo_.slot());
  if (profiles().device(profile) >= 0) {
    if (listSetups(profile, app)) show(app);
    return;
  }
  // No device on this slot yet, so pick one first.
  kind_ = Kind::SetupDevice;
  std::snprintf(title_, sizeof(title_), "Load setup");
  count_ = 0;
  selected_ = 0;
  for (int p = 0; p < profiles().count() && count_ < kMaxItems; ++p) {
    if (profiles().device(p) >= 0) items_[count_++] = static_cast<int16_t>(p);
  }
  if (count_ == 0) {
    app.toast("No devices in /midi/devices");
    return;
  }
  show(app);
}

void LfoPickerScreen::move(int direction) {
  if (count_ == 0) return;
  int i = selected_;
  for (int tries = 0; tries < count_; ++tries) {
    i += direction;
    if (i < 0 || i >= count_) return;  // stays on the last row it could reach
    if (items_[i] >= 0) {
      selected_ = i;
      return;
    }
  }
}

void LfoPickerScreen::fillRow(int item, ListRow& row, char* label, int labelSize) {
  row = ListRow{};
  row.label = label;
  label[0] = '\0';
  const int16_t id = items_[item];
  switch (kind_) {
    case Kind::Device:
    case Kind::SetupDevice: {
      const ProfileEntry& p = profiles().at(id);
      std::snprintf(label, static_cast<size_t>(labelSize), "%s", p.name);
      if (p.device >= 0) {
        // Charts are the plain ones; the others say where they go.
      } else if (p.port == ProfilePort::Synth) {
        std::snprintf(row.value, sizeof(row.value), "internal");
        row.valueColor = kTextDim;
      } else if (p.channel >= 0) {
        std::snprintf(row.value, sizeof(row.value), "ch%d", p.channel + 1);
        row.valueColor = kTextDim;
      }
      if (kind_ == Kind::SetupDevice) row.opens = true;
      break;
    }
    case Kind::Cc: {
      const DeviceMap* map = lfo_.deviceMap(profile_);
      if (!map) break;
      if (id < 0) {
        std::snprintf(label, static_cast<size_t>(labelSize), "%s", map->sectionName(-1 - id));
        row.info = true;
        break;
      }
      const DeviceCc& e = map->at(id);
      std::snprintf(label, static_cast<size_t>(labelSize), "%s", map->name(e));
      const char* tag = ccKindTag(e.kind);
      std::snprintf(row.value, sizeof(row.value), "%s%s%d", tag, *tag ? "  " : "", e.cc);
      row.valueColor = e.kind == CcKind::Continuous ? kText : kTextDim;
      break;
    }
    case Kind::Setup: {
      const Setup& setup = setups_->setups[id];
      std::snprintf(label, static_cast<size_t>(labelSize), "%s", setup.name);
      std::snprintf(row.value, sizeof(row.value), setup.count == 1 ? "%d slot" : "%d slots",
                    setup.count);
      row.valueColor = kTextDim;
      break;
    }
  }
}

bool LfoPickerScreen::onKey(const KeyAction& key, App& app) {
  constexpr int kPage = 8;
  switch (key.action) {
    case Action::Up: move(-1); return true;
    case Action::Down: move(1); return true;
    case Action::Left:
    case Action::Dec:
      for (int i = 0; i < kPage; ++i) move(-1);
      return true;
    case Action::Right:
    case Action::Inc:
      for (int i = 0; i < kPage; ++i) move(1);
      return true;
    case Action::Enter: pick(app); return true;
    default: return false;  // Back leaves
  }
}

void LfoPickerScreen::pick(App& app) {
  if (count_ == 0 || items_[selected_] < 0) return;
  const int id = items_[selected_];
  const int slot = lfo_.slot();
  switch (kind_) {
    case Kind::Device:
      lfo_.setProfile(slot, id);
      app.pop();
      return;
    case Kind::Cc: {
      const DeviceMap* map = lfo_.deviceMap(profile_);
      if (!map) return;
      const DeviceCc& e = map->at(id);
      {
        LfoMode::Lock lock(lfo_);
        // Over the whole range the chart gives it, the wrong way round if it was inverted.
        seq::CcMod& m = lfo_.mod(slot);
        const bool inverted = m.low > m.high;
        m.low = inverted ? e.max : e.min;
        m.high = inverted ? e.min : e.max;
      }
      lfo_.setCc(slot, e.cc);
      app.pop();
      return;
    }
    case Kind::SetupDevice:
      if (listSetups(id, app)) scroll_ = 0;
      return;
    case Kind::Setup: {
      const Setup& setup = setups_->setups[id];
      // Ask before writing over slots that are in use.
      int used = 0;
      for (int i = 0; i < setup.count && slot + i < kLfoSlots; ++i) {
        if (lfo_.mod(slot + i).source != seq::ModSource::Off) ++used;
      }
      if (used > 0) {
        char question[48];
        const int last = std::min(slot + setup.count, kLfoSlots);
        if (last - slot == 1) {
          std::snprintf(question, sizeof(question), "Replace slot %d?", slot + 1);
        } else {
          std::snprintf(question, sizeof(question), "Replace slots %d-%d?", slot + 1, last);
        }
        app.confirm(question, this, kConfirmLoad);
        return;
      }
      load(app);
      return;
    }
  }
}

void LfoPickerScreen::onConfirm(int id, App& app) {
  if (id == kConfirmLoad) load(app);
}

void LfoPickerScreen::load(App& app) {
  if (kind_ != Kind::Setup || count_ == 0 || !setups_) return;
  const Setup& setup = setups_->setups[items_[selected_]];
  const int slot = lfo_.slot();
  const int filled = applySetup(setup, setups_->channel, lfo_, slot, profile_);
  char text[48];
  if (filled == 1) {
    std::snprintf(text, sizeof(text), "%s: slot %d", setup.name, slot + 1);
  } else {
    std::snprintf(text, sizeof(text), "%s: slots %d-%d", setup.name, slot + 1, slot + filled);
  }
  app.pop();
  app.toast(text);
}

void LfoPickerScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  const Rect area = body.inset(2);
  const int visible = std::max(1, area.h / kListRowHeight);
  if (selected_ < scroll_) scroll_ = selected_;
  if (selected_ >= scroll_ + visible) scroll_ = selected_ - visible + 1;
  // Keep a section's header in view with its first row.
  if (scroll_ > 0 && scroll_ == selected_ && items_[scroll_ - 1] < 0) --scroll_;
  scroll_ = std::max(0, std::min(scroll_, std::max(0, count_ - visible)));

  // Only the rows on screen are built, since a chart can have a couple of hundred.
  constexpr int kWindow = 16;
  ListRow rows[kWindow];
  char labels[kWindow][36];
  const int shown = std::min({visible, count_ - scroll_, kWindow});
  for (int i = 0; i < shown; ++i) fillRow(scroll_ + i, rows[i], labels[i], sizeof(labels[0]));
  const bool scrolls = count_ > visible;
  int windowScroll = 0;
  drawList(canvas, {area.x, area.y, area.w - (scrolls ? 5 : 0), area.h}, rows, shown,
           selected_ - scroll_, windowScroll);
  if (scrolls) {
    const int trackH = visible * kListRowHeight - 2;
    const int thumbH = std::max(6, trackH * visible / count_);
    const int thumbY = area.y + (trackH - thumbH) * scroll_ / std::max(1, count_ - visible);
    canvas.vline(area.right() - 1, area.y, trackH, kPanelHi);
    canvas.fillRect(area.right() - 2, thumbY, 2, thumbH, kTextDim);
  }
}

}  // namespace ui
