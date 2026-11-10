#include "ui/lfo_screens.h"

#include <algorithm>
#include <cstdio>

#include "ui/app.h"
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
  ListRow& value = add(kValue, "  Now");
  value.info = true;
  const int v = m.source == seq::ModSource::Off ? -1 : lfo_.value(s);
  if (v >= 0) {
    fmt(value, "%d", v);
    value.bar = static_cast<float>(v) / 127.0f;
  } else {
    std::snprintf(value.value, sizeof(value.value), "-");
    value.valueColor = kTextDim;
  }
  std::snprintf(add(kSource, "Source").value, sizeof(rows[0].value), "%s",
                kSources[static_cast<int>(m.source)]);
  std::snprintf(add(kSynth, "Synth").value, sizeof(rows[0].value), "%s",
                profiles().at(lfo_.profile(s)).name);
  fmt(add(kChannel, "Channel"), "%d", (m.channel < 0 ? 0 : m.channel) + 1);
  formatCc(lfo_.profile(s), m.cc, add(kCc, "CC").value, sizeof(rows[0].value));
  fmt(add(kLow, "Low"), "%d", m.low);
  fmt(add(kHigh, "High"), "%d", m.high);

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
    case kCc: m.cc = static_cast<uint8_t>(step(m.cc, 1, 10, 0, 127)); break;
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
  (void)app;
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
  if (key.action == Action::Enter) d = 1;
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

}  // namespace ui
