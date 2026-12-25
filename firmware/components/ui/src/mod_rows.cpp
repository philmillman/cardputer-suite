#include "ui/mod_rows.h"

#include <algorithm>
#include <cstdio>

#include "ui/lfo_mode.h"
#include "ui/theme.h"

namespace ui {
namespace {

int wrap(int value, int count) { return ((value % count) + count) % count; }

const char* const kSources[] = {"Off", "LFO", "Envelope", "Motion"};
const char* const kShapes[] = {"Sine", "Triangle", "Ramp", "Saw", "Square", "S&H", "Smooth rnd"};
const char* const kTriggers[] = {"Every note", "Legato", "Each bar", "Each shake"};
const char* const kAxes[] = {"Tilt X", "Tilt Y", "Shake"};
constexpr int kSourceCount = static_cast<int>(seq::ModSource::Motion) + 1;
constexpr int kTriggerCount = static_cast<int>(seq::EnvTrigger::Shake) + 1;
constexpr int kAxisCount = static_cast<int>(seq::MotionAxis::Shake) + 1;

}  // namespace

const char* sourceTag(seq::ModSource source) {
  switch (source) {
    case seq::ModSource::Lfo: return "LFO";
    case seq::ModSource::Envelope: return "ENV";
    case seq::ModSource::Motion: return "MOT";
    default: return "--";
  }
}

uint8_t sourceColor(seq::ModSource source) {
  switch (source) {
    case seq::ModSource::Lfo: return kAccent;
    case seq::ModSource::Envelope: return kInfo;
    case seq::ModSource::Motion: return kGood;
    default: return kLine;
  }
}

int addSourceRow(const seq::CcMod& m, ListRow* rows, int* ids, int n) {
  rows[n] = ListRow{};
  rows[n].label = "Source";
  std::snprintf(rows[n].value, sizeof(rows[n].value), "%s",
                kSources[static_cast<int>(m.source)]);
  ids[n] = kRowSource;
  return n + 1;
}

int addPolarityRow(const seq::CcMod& m, ListRow* rows, int* ids, int n) {
  rows[n] = ListRow{};
  rows[n].label = "Polarity";
  std::snprintf(rows[n].value, sizeof(rows[n].value), "%s", m.bipolar ? "Bipolar" : "Unipolar");
  ids[n] = kRowPolarity;
  return n + 1;
}

const char* rangeLabel(const seq::CcMod& m, bool second) {
  if (m.bipolar) return second ? "  Depth" : "  Centre";
  return second ? "  High" : "  Low";
}

void changeRange(seq::CcMod& m, bool second, int d, bool big) {
  const int amount = d * (big ? 10 : 1);
  if (!second) {
    m.low = static_cast<uint8_t>(std::clamp(m.low + amount, 0, 127));
  } else if (m.bipolar) {
    m.depth = static_cast<int8_t>(std::clamp(m.depth + amount, -seq::kMaxDepth, seq::kMaxDepth));
  } else {
    m.high = static_cast<uint8_t>(std::clamp(m.high + amount, 0, 127));
  }
}

void formatDepth(int depth, char* out, int size) {
  std::snprintf(out, static_cast<size_t>(size), depth == 0 ? "0" : "%+d", depth);
}

void rangeSpan(const seq::CcMod& m, int& lo, int& hi) {
  const int a = m.valueAt(0.0f);
  const int b = m.valueAt(1.0f);
  lo = std::min(a, b);
  hi = std::max(a, b);
}

int addSourceSettings(const seq::CcMod& m, ListRow* rows, int* ids, int n) {
  auto add = [&](int id, const char* label) -> ListRow& {
    rows[n] = ListRow{};
    rows[n].label = label;
    ids[n] = id;
    return rows[n++];
  };
  auto text = [](ListRow& r, const char* v) { std::snprintf(r.value, sizeof(r.value), "%s", v); };
  auto percent = [](ListRow& r, int v) { std::snprintf(r.value, sizeof(r.value), "%d%%", v); };
  if (m.source == seq::ModSource::Lfo) {
    text(add(kRowShape, "Shape"), kShapes[static_cast<int>(m.lfo.shape)]);
    ListRow& period = add(kRowPeriod, "Period");
    formatTicks(m.lfo.periodTicks, period.value, sizeof(period.value));
    percent(add(kRowPhase, "Phase"), m.lfo.phase);
    text(add(kRowRetrigger, "Restart on note"), m.lfo.retrigger ? "Yes" : "No");
  } else if (m.source == seq::ModSource::Envelope) {
    text(add(kRowTrigger, "Trigger"), kTriggers[static_cast<int>(m.env.trigger)]);
    text(add(kRowOneShot, "One shot"), m.env.oneShot ? "Yes" : "No");
    ListRow& attack = add(kRowAttack, "Attack");
    formatTicks(m.env.attackTicks, attack.value, sizeof(attack.value));
    ListRow& decay = add(kRowDecay, "Decay");
    formatTicks(m.env.decayTicks, decay.value, sizeof(decay.value));
    percent(add(kRowSustain, "Sustain"), m.env.sustain);
    ListRow& release = add(kRowRelease, "Release");
    formatTicks(m.env.releaseTicks, release.value, sizeof(release.value));
  } else if (m.source == seq::ModSource::Motion) {
    text(add(kRowAxis, "Moved by"), kAxes[static_cast<int>(m.motion.axis)]);
  }
  return n;
}

bool changeSourceRow(seq::CcMod& m, int id, int d, bool big) {
  auto step = [&](int v, int small, int large, int lo, int hi) {
    return std::clamp(v + d * (big ? large : small), lo, hi);
  };
  switch (id) {
    case kRowSource:
      m.source = static_cast<seq::ModSource>(wrap(static_cast<int>(m.source) + d, kSourceCount));
      return true;
    case kRowPolarity:
      m.setBipolar(!m.bipolar);
      return true;
    case kRowShape:
      m.lfo.shape = static_cast<seq::LfoShape>(wrap(static_cast<int>(m.lfo.shape) + d, 7));
      return true;
    case kRowPeriod:
      m.lfo.periodTicks = static_cast<uint16_t>(nextLfoPeriod(m.lfo.periodTicks, d));
      return true;
    case kRowPhase: m.lfo.phase = static_cast<uint8_t>(step(m.lfo.phase, 5, 25, 0, 95)); return true;
    case kRowRetrigger: m.lfo.retrigger = !m.lfo.retrigger; return true;
    case kRowTrigger:
      m.env.trigger =
          static_cast<seq::EnvTrigger>(wrap(static_cast<int>(m.env.trigger) + d, kTriggerCount));
      return true;
    case kRowOneShot: m.env.oneShot = !m.env.oneShot; return true;
    case kRowAttack:
      m.env.attackTicks = static_cast<uint16_t>(nextEnvTime(m.env.attackTicks, d));
      return true;
    case kRowDecay:
      m.env.decayTicks = static_cast<uint16_t>(nextEnvTime(m.env.decayTicks, d));
      return true;
    case kRowSustain:
      m.env.sustain = static_cast<uint8_t>(step(m.env.sustain, 5, 25, 0, 100));
      return true;
    case kRowRelease:
      m.env.releaseTicks = static_cast<uint16_t>(nextEnvTime(m.env.releaseTicks, d));
      return true;
    case kRowAxis:
      m.motion.axis =
          static_cast<seq::MotionAxis>(wrap(static_cast<int>(m.motion.axis) + d, kAxisCount));
      return true;
    default:
      return false;
  }
}

}  // namespace ui
