#include "sistra/pages.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "sistra/project_io.h"
#include "ui/app.h"
#include "ui/theme.h"

namespace sistra {
namespace {

using ui::Canvas;
using ui::Font;
using ui::Align;

constexpr uint32_t kFlashMs = 90;
constexpr char kPadKeys[] = "12345678qwertyui";

int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

int directionOf(const ui::KeyAction& key) {
  if (key.action == ui::Action::Inc) return 1;
  if (key.action == ui::Action::Dec) return -1;
  return 0;
}

int sideOf(const ui::KeyAction& key) {
  if (key.action == ui::Action::Inc || key.action == ui::Action::Right) return 1;
  if (key.action == ui::Action::Dec || key.action == ui::Action::Left) return -1;
  return 0;
}

bool isChar(const ui::KeyAction& key, char c) {
  return key.action == ui::Action::Char && key.pressed && key.ch == c;
}

void formatBpm(uint32_t hundredths, char* out, size_t size) {
  std::snprintf(out, size, "%lu.%lu", static_cast<unsigned long>(hundredths / 100),
                static_cast<unsigned long>(hundredths % 100 / 10));
}

// A step's gate, in steps: "1", "1.5", "1/8".
void formatGate(uint8_t gate, char* out, size_t size) {
  if (gate % kGateUnit == 0) {
    std::snprintf(out, size, "%d", gate / kGateUnit);
  } else if (gate < kGateUnit) {
    std::snprintf(out, size, "%d/8", gate);
  } else {
    std::snprintf(out, size, "%d.%d", gate / kGateUnit, (gate % kGateUnit) * 10 / kGateUnit);
  }
}

void formatMs(float ms, char* out, size_t size) {
  if (ms <= 0.0f) {
    std::snprintf(out, size, "0");
  } else if (ms < 1000.0f) {
    std::snprintf(out, size, "%dms", static_cast<int>(ms + 0.5f));
  } else {
    std::snprintf(out, size, "%d.%ds", static_cast<int>(ms / 1000.0f),
                  static_cast<int>(ms / 100.0f) % 10);
  }
}

void formatLock(Param p, int value, const Studio& studio, char* out, size_t size) {
  switch (p) {
    case Param::Pitch:
      std::snprintf(out, size, "%+d", value - 64);
      break;
    case Param::Start:
      std::snprintf(out, size, "%d%%", value * 100 / 256);
      break;
    case Param::Cutoff:
      std::snprintf(out, size, "%dHz", static_cast<int>(cutoffHz(static_cast<uint8_t>(value))));
      break;
    case Param::Sample: {
      const SampleSlot& slot = studio.project().samples[value];
      const char* leaf = std::strrchr(slot.path, '/');
      char name[32];
      displayName(leaf ? leaf + 1 : slot.path, name, sizeof(name));
      std::snprintf(out, size, "%s", slot.used() ? name : "-");
      break;
    }
    case Param::Reverse:
      std::snprintf(out, size, "%s", value ? "back" : "fwd");
      break;
    case Param::LfoDepth:
    case Param::FenvAmount:
      std::snprintf(out, size, value == 100 ? "0%%" : "%+d%%", value - 100);
      break;
    default:
      std::snprintf(out, size, "%d", value);
      break;
  }
}

const char* loopName(LoopMode m) {
  switch (m) {
    case LoopMode::Forward: return "Forward";
    case LoopMode::PingPong: return "Ping-pong";
    default: return "Off";
  }
}

const char* filterName(FilterType f) {
  switch (f) {
    case FilterType::LowPass: return "Low-pass";
    case FilterType::HighPass: return "High-pass";
    case FilterType::BandPass: return "Band-pass";
    default: return "Off";
  }
}

const char* targetName(ModTarget t) {
  static const char* const kNames[] = {"Off", "Pitch", "Cutoff", "Level", "Start"};
  const int i = static_cast<int>(t);
  return i >= 0 && i < static_cast<int>(ModTarget::kCount) ? kNames[i] : "?";
}

const char* shapeName(LfoShape s) {
  static const char* const kNames[] = {"Sine", "Triangle", "Ramp", "Square", "S&H", "Smooth"};
  const int i = static_cast<int>(s);
  return i >= 0 && i < static_cast<int>(LfoShape::kCount) ? kNames[i] : "?";
}

const char* triggerName(LfoTrigger t) {
  static const char* const kNames[] = {"Free", "Each hit", "Each shake"};
  const int i = static_cast<int>(t);
  return i >= 0 && i < static_cast<int>(LfoTrigger::kCount) ? kNames[i] : "?";
}

// A depth, -100..100, with its sign.
void depthText(char* out, size_t size, int value) {
  std::snprintf(out, size, value == 0 ? "0%%" : "%+d%%", value);
}

void percent(char* out, size_t size, int value127) {
  std::snprintf(out, size, "%d%%", value127 * 100 / 127);
}

}  // namespace

void shortName(const Studio& studio, int track, char* out, int chars) {
  char name[40];
  studio.sampleName(track, name, sizeof(name));
  int n = 0;
  for (int i = 0; name[i] && n < chars; ++i) out[n++] = name[i];
  out[n] = '\0';
}

void drawTransport(Canvas& canvas, const ui::Rect& body, const Studio& studio) {
  const Player& player = studio.player();
  const Project& p = studio.project();
  const bool playing = player.playing();
  const ui::Rect badge{ui::kMargin, body.y + 1, 30, 11};
  canvas.fillRect(badge, playing ? ui::kGood : ui::kPanelHi);
  canvas.text(badge, playing ? "PLAY" : "STOP", playing ? ui::kBlack : ui::kTextDim, Font::Small,
              Align::Center);
  int x = badge.right() + 4;
  if (studio.recording()) {
    const ui::Rect rec{x, body.y + 1, 22, 11};
    canvas.fillRect(rec, ui::kBad);
    canvas.text(rec, "REC", ui::kBlack, Font::Small, Align::Center);
    x = rec.right() + 4;
  }
  char text[24];
  std::snprintf(text, sizeof(text), "P%02d", player.pattern() + 1);
  x += canvas.text(x, body.y + 3, text, ui::kWhite) + 2;
  if (player.queuedPattern() >= 0) {
    std::snprintf(text, sizeof(text), ">%02d", player.queuedPattern() + 1);
    x += canvas.text(x, body.y + 3, text, ui::kWarn) + 2;
  } else if (player.chainIndex() >= 0) {
    std::snprintf(text, sizeof(text), "chain %d", player.chainIndex() + 1);
    x += canvas.text(x, body.y + 3, text, ui::kInfo) + 2;
  }
  // The tempo at the right, and the swing if there is any.
  char bpm[12];
  formatBpm(player.bpmHundredths(), bpm, sizeof(bpm));
  if (p.externalClock) {
    std::snprintf(text, sizeof(text), "MIDI %s", bpm);
  } else if (p.swing > 50) {
    std::snprintf(text, sizeof(text), "%s sw%d", bpm, p.swing);
  } else {
    std::snprintf(text, sizeof(text), "%s BPM", bpm);
  }
  const int w = Canvas::textWidth(text, Font::Small);
  canvas.text(Canvas::kWidth - ui::kMargin - w, body.y + 3, text,
              p.externalClock ? ui::kInfo : ui::kTextDim);
  const float loading = studio.loadProgress();
  if (loading >= 0.0f) {
    ui::drawBar(canvas, {x + 4, body.y + 5, 30, 3}, loading, ui::kInfo, ui::kPanel);
  }
}

// ---- Pads ----

int PadsScreen::padFor(char key) {
  for (int i = 0; i < kTracks; ++i) {
    if (kPadKeys[i] == key) return i;
  }
  return -1;
}

bool PadsScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  (void)app;
  if (key.action == ui::Action::Char) {
    const int pad = padFor(key.ch);
    if (pad >= 0) {
      if (key.pressed && !held_[pad]) {
        held_[pad] = true;
        studio_.selectTrack(pad);
        studio_.padOn(pad);
      } else if (!key.pressed && held_[pad]) {
        held_[pad] = false;
        studio_.padOff(pad);
      }
      return true;
    }
    if (key.pressed && key.ch == ' ') {
      studio_.togglePlay();
      return true;
    }
    return key.pressed;  // every other plain key is quiet here
  }
  if (key.action == ui::Action::Enter) {
    studio_.setRecording(!studio_.recording());
    return true;
  }
  return false;
}

void PadsScreen::onHide(ui::App&) {
  for (int t = 0; t < kTracks; ++t) {
    if (held_[t]) studio_.padOff(t);
    held_[t] = false;
  }
}

void PadsScreen::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  drawTransport(canvas, body, studio_);
  const int padW = (Canvas::kWidth - 2 * ui::kMargin) / 8;
  const int padH = 40;
  const int top = body.y + 16;
  for (int i = 0; i < kTracks; ++i) {
    const ui::Rect r{ui::kMargin + (i % 8) * padW, top + (i / 8) * (padH + 4), padW - 3, padH};
    const bool held = held_[i];
    const bool muted = studio_.project().tracks[i].muted;
    canvas.fillRect(r, held ? ui::kAccent : (i == studio_.track() ? ui::kPanelHi : ui::kPanel));
    char label[3] = {static_cast<char>(kPadKeys[i] >= 'a' ? kPadKeys[i] - 32 : kPadKeys[i]), 0, 0};
    canvas.text(r.x + 3, r.y + 3, label, held ? ui::kBlack : ui::kAccent, Font::Medium);
    char name[8];
    shortName(studio_, i, name, 4);
    canvas.text(r.x + 2, r.y + r.h - 10, name,
                held ? ui::kBlack : (muted ? ui::kLine : ui::kTextDim));
  }
  canvas.text({0, body.bottom() - 10, Canvas::kWidth, 10},
              studio_.recording() ? "Recording onto steps  Enter stops" : "Enter records onto steps",
              ui::kTextDim, Font::Small, Align::Center);
}

// ---- Patterns ----

bool PatternsScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  const int t = studio_.track();
  switch (key.action) {
    case ui::Action::Up:
      studio_.selectTrack(t % 8 == 0 ? t + 7 : t - 1);
      return true;
    case ui::Action::Down:
      studio_.selectTrack(t % 8 == 7 ? t - 7 : t + 1);
      return true;
    case ui::Action::Left:
    case ui::Action::Right:
      studio_.selectTrack((t + 8) % kTracks);
      return true;
    case ui::Action::Enter:
      app.setPage(kStepsPage);
      return true;
    case ui::Action::Inc:
    case ui::Action::Dec: {
      const int from = studio_.player().queuedPattern() >= 0 ? studio_.player().queuedPattern()
                                                             : studio_.pattern();
      studio_.queuePattern((from + directionOf(key) + kPatterns) % kPatterns);
      return true;
    }
    case ui::Action::Char:
      if (!key.pressed) return false;
      switch (key.ch) {
        case ' ':
          studio_.togglePlay();
          return true;
        case 'm':
          studio_.toggleMute(t);
          return true;
        case 's':
          studio_.toggleSolo(t);
          return true;
        case 't':
          studio_.tap();
          return true;
        case 'p':
          app.push(&pads_);
          return true;
        case 'a':
          studio_.padOn(t);
          return true;
        case 'c': {
          const int to = (studio_.pattern() + 1) % kPatterns;
          studio_.copyPatternTo(to);
          char text[32];
          std::snprintf(text, sizeof(text), "Copied to pattern %d", to + 1);
          app.toast(text);
          return true;
        }
        case 'x':
          app.confirm("Clear this track's steps?", this, 1);
          return true;
        default:
          return false;
      }
    default:
      return false;
  }
}

void PatternsScreen::onConfirm(int id, ui::App&) {
  if (id == 1) studio_.clearTrack();
}

void PatternsScreen::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  drawTransport(canvas, body, studio_);
  const Project& p = studio_.project();
  const Player& player = studio_.player();
  const int pattern = studio_.pattern();
  bool anySolo = false;
  for (const Track& t : p.tracks) anySolo = anySolo || t.solo;
  constexpr int kRowH = 12;
  constexpr int kCell = 5;
  const int colW = (Canvas::kWidth - 2 * ui::kMargin) / 2;
  const int top = body.y + 15;
  for (int t = 0; t < kTracks; ++t) {
    const int x = ui::kMargin + (t / 8) * (colW + 2);
    const int y = top + (t % 8) * kRowH;
    const Track& track = p.tracks[t];
    if (t == studio_.track()) canvas.fillRect(x - 2, y - 1, colW, kRowH, ui::kPanelHi);
    // A track flashes as it plays.
    const uint32_t hits = player.hits(t);
    if (hits != seenHits_[t]) {
      seenHits_[t] = hits;
      flashUntil_[t] = app.now() + kFlashMs;
    }
    const bool flash = app.now() < flashUntil_[t];
    char num[4];
    std::snprintf(num, sizeof(num), "%d", t + 1);
    const bool audible = !track.muted && (!anySolo || track.solo);
    canvas.text({x, y + 1, 12, 9}, num, flash ? ui::kAccent : ui::kTextDim, Font::Small,
                Align::Right);
    char name[6];
    shortName(studio_, t, name, 3);
    canvas.text(x + 14, y + 1, name,
                track.solo ? ui::kWarn : (audible ? ui::kText : ui::kLine));
    const int len = p.lengths[pattern][t];
    const int position = player.playing() ? player.trackStep(t) : -1;
    // Sixteen steps at a time: the sixteen with the playhead in, or the first.
    const int page = position >= 0 ? position / 16 : 0;
    const int cellsX = x + 34;
    for (int i = 0; i < 16; ++i) {
      const int index = page * 16 + i;
      if (index >= len) break;
      const int cx = cellsX + i * kCell;
      const bool on = p.steps.find(pattern, t, index) != nullptr;
      uint8_t color = on ? (p.locks.any(pattern, t, index) ? ui::kAccent : ui::kInfo)
                         : (i % 4 == 0 ? ui::kLine : ui::kPanel);
      if (on && !audible) color = ui::kTextDim;
      if (index == position) color = on ? ui::kWhite : ui::kTextDim;
      canvas.fillRect(cx, y + 2, kCell - 1, 7, color);
    }
    if (len > 16) {
      char pages[6];
      std::snprintf(pages, sizeof(pages), "%d", page + 1);
      canvas.text(cellsX + 16 * kCell + 1, y + 1, pages, ui::kLine);
    }
  }
}

// ---- Steps ----

bool StepsScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  const int length = std::max(1, studio_.length());
  cursor_ = std::min(cursor_, length - 1);
  switch (key.action) {
    case ui::Action::Left:
      cursor_ = (cursor_ + length - 1) % length;
      return true;
    case ui::Action::Right:
      cursor_ = (cursor_ + 1) % length;
      return true;
    case ui::Action::Up:
      cursor_ = (cursor_ + length - std::min(8, length)) % length;
      return true;
    case ui::Action::Down:
      cursor_ = (cursor_ + std::min(8, length)) % length;
      return true;
    case ui::Action::Enter:
      studio_.toggleStep(cursor_);
      if (studio_.error()[0]) app.toast(studio_.error());
      return true;
    case ui::Action::Inc:
    case ui::Action::Dec: {
      const int d = directionOf(key);
      switch (mode_) {
        case Mode::Field: {
          int step = key.big ? 10 : 1;
          if (field_ == Studio::Field::Probability) step = key.big ? 25 : 5;
          studio_.changeStep(cursor_, field_, d * step);
          break;
        }
        case Mode::Lock: {
          int step = key.big ? 8 : 1;
          if (lock_ == Param::Start) step = key.big ? 32 : 4;
          if (lock_ == Param::Pitch) step = key.big ? 12 : 1;
          if (lock_ == Param::LfoDepth || lock_ == Param::FenvAmount) step = key.big ? 10 : 1;
          studio_.changeLock(cursor_, lock_, d * step);
          break;
        }
        case Mode::Length:
          studio_.setLength(length + d * (key.big ? 16 : 1));
          break;
        case Mode::Speed:
          studio_.setStepTicks(d);
          break;
      }
      return true;
    }
    case ui::Action::Char: {
      if (!key.pressed) return false;
      switch (key.ch) {
        case 'v': mode_ = Mode::Field; field_ = Studio::Field::Velocity; return true;
        case 'g': mode_ = Mode::Field; field_ = Studio::Field::Gate; return true;
        case 'c': mode_ = Mode::Field; field_ = Studio::Field::Probability; return true;
        case 'x': mode_ = Mode::Field; field_ = Studio::Field::Ratchet; return true;
        case 'n': mode_ = Mode::Field; field_ = Studio::Field::Nudge; return true;
        case 'k': mode_ = Mode::Length; return true;
        case 'z': mode_ = Mode::Speed; return true;
        case 'l':
          if (mode_ == Mode::Lock) {
            lock_ = static_cast<Param>((static_cast<int>(lock_) + 1) %
                                       static_cast<int>(Param::kCount));
          }
          mode_ = Mode::Lock;
          return true;
        case 'd':
          if (mode_ == Mode::Lock) studio_.clearLock(cursor_, lock_);
          return true;
        case '[':
          studio_.selectTrack((studio_.track() + kTracks - 1) % kTracks);
          return true;
        case ']':
          studio_.selectTrack((studio_.track() + 1) % kTracks);
          return true;
        case ' ':
          studio_.togglePlay();
          return true;
        case 'a':
          studio_.padOn(studio_.track());
          return true;
        case 'p':
          app.push(&pads_);
          return true;
        default:
          return false;
      }
    }
    default:
      return false;
  }
}

void StepsScreen::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  const Project& p = studio_.project();
  const Player& player = studio_.player();
  const int track = studio_.track();
  const int pattern = studio_.pattern();
  const int length = std::max(1, studio_.length());
  cursor_ = std::min(cursor_, length - 1);
  char text[48];

  // Which track, how long, how fast, and which sixteen.
  char name[24];
  studio_.sampleName(track, name, sizeof(name));
  std::snprintf(text, sizeof(text), "T%d %s", track + 1, name);
  canvas.text(ui::kMargin, body.y + 2, text, ui::kText, Font::Small, 130);
  const int page = cursor_ / 16;
  const int pages = (length + 15) / 16;
  std::snprintf(text, sizeof(text), "%d %s  %d/%d", length,
                stepTicksName(p.tracks[track].stepTicks), page + 1, pages);
  const int w = Canvas::textWidth(text, Font::Small);
  canvas.text(Canvas::kWidth - ui::kMargin - w, body.y + 2, text,
              mode_ == Mode::Length || mode_ == Mode::Speed ? ui::kAccent : ui::kTextDim);
  if (player.playing()) canvas.fillRect(Canvas::kWidth - ui::kMargin - w - 8, body.y + 4, 4, 4,
                                        ui::kGood);

  // The grid: two rows of eight.
  const int position = player.playing() ? player.trackStep(track) : -1;
  const int cellW = (Canvas::kWidth - 2 * ui::kMargin) / 8;
  const int cellH = 29;
  const int gridTop = body.y + 12;
  for (int i = 0; i < 16; ++i) {
    const int index = page * 16 + i;
    const ui::Rect cell{ui::kMargin + (i % 8) * cellW, gridTop + (i / 8) * (cellH + 2),
                        cellW - 2, cellH};
    if (index >= length) continue;
    const Step* st = p.steps.find(pattern, track, index);
    uint8_t fill = i % 4 == 0 ? ui::kPanelHi : ui::kPanel;
    if (st) fill = st->probability < 100 ? ui::kInfoDim : ui::kAccentDim;
    canvas.fillRect(cell, fill);
    if (st) {
      // Velocity as a bar up the left.
      const int bar = (cell.h - 2) * st->velocity / 127;
      canvas.fillRect(cell.x + 1, cell.bottom() - 1 - bar, 2, bar, ui::kAccent);
      if (st->ratchet > 1) {
        std::snprintf(text, sizeof(text), "x%d", st->ratchet);
        canvas.text(cell.x + 5, cell.y + 12, text, ui::kWhite);
      }
      if (st->nudge != 0) {
        canvas.text(cell.x + cell.w - 7, cell.y + 12, st->nudge < 0 ? "<" : ">", ui::kTextDim);
      }
      if (p.locks.any(pattern, track, index)) canvas.fillRect(cell.x + cell.w - 5, cell.y + 2, 3, 3, ui::kWarn);
    }
    std::snprintf(text, sizeof(text), "%d", index + 1);
    canvas.text(cell.x + 5, cell.y + 2, text, st ? ui::kText : ui::kLine);
    if (index == position) canvas.rect(cell, ui::kWhite);
    if (index == cursor_) {
      canvas.rect(cell.x - 1, cell.y - 1, cell.w + 2, cell.h + 2, ui::kAccent);
    }
  }

  // The setting being changed, for the step under the cursor.
  const int infoY = gridTop + 2 * (cellH + 2) + 2;
  canvas.hline(ui::kMargin, infoY - 1, Canvas::kWidth - 2 * ui::kMargin, ui::kLine);
  const Step* st = p.steps.find(pattern, track, cursor_);
  int x = ui::kMargin;
  auto field = [&](const char* label, const char* value, bool active) {
    const int lw = Canvas::textWidth(label, Font::Small);
    const int vw = Canvas::textWidth(value, Font::Small);
    if (active) canvas.fillRect(x - 2, infoY + 1, lw + vw + 7, 11, ui::kPanelHi);
    canvas.text(x, infoY + 3, label, active ? ui::kAccent : ui::kTextDim);
    canvas.text(x + lw + 3, infoY + 3, value, active ? ui::kWhite : (st ? ui::kText : ui::kLine));
    x += lw + vw + 9;
  };
  const Step shown = st ? *st : Step{};
  char v[12];
  std::snprintf(v, sizeof(v), "%d", shown.velocity);
  field("V", v, mode_ == Mode::Field && field_ == Studio::Field::Velocity);
  formatGate(shown.gate, v, sizeof(v));
  field("G", v, mode_ == Mode::Field && field_ == Studio::Field::Gate);
  std::snprintf(v, sizeof(v), "%d%%", shown.probability);
  field("C", v, mode_ == Mode::Field && field_ == Studio::Field::Probability);
  std::snprintf(v, sizeof(v), "%d", shown.ratchet);
  field("X", v, mode_ == Mode::Field && field_ == Studio::Field::Ratchet);
  std::snprintf(v, sizeof(v), "%+d", shown.nudge);
  field("N", v, mode_ == Mode::Field && field_ == Studio::Field::Nudge);

  // The lock line: which parameter, and its value on this step.
  const int lockY = infoY + 14;
  const bool locking = mode_ == Mode::Lock;
  const int locked = p.locks.get(pattern, track, cursor_, lock_);
  const int value = locked >= 0 ? locked : lockDefault(p.tracks[track], lock_);
  formatLock(lock_, value, studio_, v, sizeof(v));
  std::snprintf(text, sizeof(text), "L %s %s", paramName(lock_), v);
  if (locking) canvas.fillRect(ui::kMargin - 2, lockY + 1, Canvas::textWidth(text, Font::Small) + 4, 11, ui::kPanelHi);
  canvas.text(ui::kMargin, lockY + 3, text, locking ? (locked >= 0 ? ui::kWarn : ui::kWhite)
                                                    : (locked >= 0 ? ui::kWarn : ui::kTextDim));
  const char* hint = locking ? (locked >= 0 ? "locked  d clears" : "track's own") : "vgcxn l k z";
  const int hw = Canvas::textWidth(hint, Font::Small);
  canvas.text(Canvas::kWidth - ui::kMargin - hw, lockY + 3, hint, ui::kLine);
}

// ---- Sound ----

void SoundScreen::build(ui::ListRow* rows) {
  const Project& p = studio_.project();
  const Sound& s = p.tracks[studio_.track()].sound;
  for (int i = 0; i < kRowCount; ++i) rows[i] = ui::ListRow{};
  auto row = [&](int i, const char* label) -> ui::ListRow& {
    rows[i].label = label;
    return rows[i];
  };
  ui::ListRow& sample = row(kSample, "Sample");
  studio_.sampleName(studio_.track(), sample.value, sizeof(sample.value));
  sample.opens = true;
  std::snprintf(row(kPitch, "Pitch").value, sizeof(rows[0].value), "%+d", s.pitch);
  std::snprintf(row(kFine, "Fine").value, sizeof(rows[0].value), "%+d ct", s.fine);
  std::snprintf(row(kStart, "Start").value, sizeof(rows[0].value), "%d.%d%%", s.start * 100 / 65536,
                s.start * 1000 / 65536 % 10);
  rows[kStart].bar = static_cast<float>(s.start) / 65535.0f;
  std::snprintf(row(kEnd, "End").value, sizeof(rows[0].value), "%d.%d%%", s.end * 100 / 65536,
                s.end * 1000 / 65536 % 10);
  rows[kEnd].bar = static_cast<float>(s.end) / 65535.0f;
  row(kCrop, "Crop to Start-End").opens = true;
  if (!studio_.sampleOf(studio_.track()).loaded()) {
    std::snprintf(rows[kCrop].value, sizeof(rows[0].value), "no sample");
    rows[kCrop].valueColor = ui::kLine;
  } else if (studio_.cropping()) {
    std::snprintf(rows[kCrop].value, sizeof(rows[0].value), "cropping");
    rows[kCrop].valueColor = ui::kWarn;
  } else if (s.start == 0 && s.end == 65535) {
    std::snprintf(rows[kCrop].value, sizeof(rows[0].value), "whole sample");
    rows[kCrop].valueColor = ui::kLine;
  }
  std::snprintf(row(kLoop, "Loop").value, sizeof(rows[0].value), "%s", loopName(s.loopMode));
  std::snprintf(row(kLoopStart, "Loop from").value, sizeof(rows[0].value), "%d%%",
                s.loop * 100 / 65536);
  if (s.loopMode == LoopMode::Off) rows[kLoopStart].valueColor = ui::kLine;
  std::snprintf(row(kReverse, "Direction").value, sizeof(rows[0].value), "%s",
                s.reverse ? "Backwards" : "Forwards");
  std::snprintf(row(kGate, "Plays").value, sizeof(rows[0].value), "%s",
                s.oneShot && s.loopMode == LoopMode::Off ? "To the end" : "While held");
  formatMs(envelopeMs(s.attack), row(kAttack, "Attack").value, sizeof(rows[0].value));
  if (s.decay == 0) {
    std::snprintf(row(kDecay, "Decay").value, sizeof(rows[0].value), "hold");
  } else {
    formatMs(envelopeMs(s.decay), row(kDecay, "Decay").value, sizeof(rows[0].value));
  }
  percent(row(kSustain, "Sustain").value, sizeof(rows[0].value), s.sustain);
  if (s.decay == 0) rows[kSustain].valueColor = ui::kLine;
  formatMs(envelopeMs(s.release), row(kRelease, "Release").value, sizeof(rows[0].value));
  std::snprintf(row(kFilter, "Filter").value, sizeof(rows[0].value), "%s", filterName(s.filter));
  std::snprintf(row(kCutoff, "Cutoff").value, sizeof(rows[0].value), "%dHz",
                static_cast<int>(cutoffHz(s.cutoff)));
  rows[kCutoff].bar = static_cast<float>(s.cutoff) / 127.0f;
  percent(row(kResonance, "Resonance").value, sizeof(rows[0].value), s.resonance);
  if (s.filter == FilterType::Off) {
    rows[kCutoff].valueColor = ui::kLine;
    rows[kResonance].valueColor = ui::kLine;
  }
  percent(row(kLevel, "Level").value, sizeof(rows[0].value), s.level);
  rows[kLevel].bar = static_cast<float>(s.level) / 127.0f;
  percent(row(kDelay, "Delay send").value, sizeof(rows[0].value), s.delaySend);
  percent(row(kReverb, "Reverb send").value, sizeof(rows[0].value), s.reverbSend);
  if (s.choke == 0) {
    std::snprintf(row(kChoke, "Choke group").value, sizeof(rows[0].value), "none");
  } else {
    std::snprintf(row(kChoke, "Choke group").value, sizeof(rows[0].value), "%d", s.choke);
  }
  std::snprintf(row(kVoices, "Notes at once").value, sizeof(rows[0].value), "%d", s.poly);
  std::snprintf(row(kNote, "MIDI note").value, sizeof(rows[0].value), "%d",
                p.trackNote(studio_.track()));

  // Modulation: what does nothing as it's set is dimmed.
  std::snprintf(row(kLfoTarget, "LFO to").value, sizeof(rows[0].value), "%s",
                targetName(s.lfoTarget));
  std::snprintf(row(kLfoShape, "  Shape").value, sizeof(rows[0].value), "%s",
                shapeName(s.lfoShape));
  std::snprintf(row(kLfoRate, "  Rate").value, sizeof(rows[0].value), "%s",
                lfoRateName(s.lfoRate));
  std::snprintf(row(kLfoTrigger, "  Restart").value, sizeof(rows[0].value), "%s",
                triggerName(s.lfoTrigger));
  depthText(row(kLfoDepth, "  Depth").value, sizeof(rows[0].value), s.lfoDepth);
  if (s.lfoTarget == ModTarget::Off) {
    for (int r : {kLfoShape, kLfoRate, kLfoTrigger, kLfoDepth}) rows[r].valueColor = ui::kLine;
  }
  depthText(row(kFenvAmount, "Filter env").value, sizeof(rows[0].value), s.fenvAmount);
  formatMs(envelopeMs(s.fenvDecay), row(kFenvDecay, "  Env decay").value, sizeof(rows[0].value));
  depthText(row(kVelCutoff, "Velocity to cutoff").value, sizeof(rows[0].value), s.velCutoff);
  if (s.filter == FilterType::Off) {
    for (int r : {kFenvAmount, kFenvDecay, kVelCutoff}) rows[r].valueColor = ui::kLine;
  } else if (s.fenvAmount == 0) {
    rows[kFenvDecay].valueColor = ui::kLine;
  }
  std::snprintf(row(kTiltXTarget, "Tilt X to").value, sizeof(rows[0].value), "%s",
                targetName(s.tiltXTarget));
  depthText(row(kTiltXDepth, "  Depth").value, sizeof(rows[0].value), s.tiltXDepth);
  if (s.tiltXTarget == ModTarget::Off) rows[kTiltXDepth].valueColor = ui::kLine;
  std::snprintf(row(kTiltYTarget, "Tilt Y to").value, sizeof(rows[0].value), "%s",
                targetName(s.tiltYTarget));
  depthText(row(kTiltYDepth, "  Depth").value, sizeof(rows[0].value), s.tiltYDepth);
  if (s.tiltYTarget == ModTarget::Off) rows[kTiltYDepth].valueColor = ui::kLine;
}

int SoundScreen::markerStep(const ui::KeyAction& key) const {
  if (key.fn) return 65536 / 8;
  if (key.shift) return 65536 / 64;
  // 5ms of the sample, however long it is.
  const SampleRef sample = studio_.sampleOf(studio_.track());
  if (!sample.loaded() || sample.frames == 0) return 256;
  const uint64_t frames = static_cast<uint64_t>(sample.rate) * 5 / 1000;
  return std::max(1, static_cast<int>(frames * 65536 / sample.frames));
}

void SoundScreen::jump(int row, int tenths) {
  Studio::Edit e(studio_);
  Sound& s = e.project().tracks[studio_.track()].sound;
  const uint16_t to = static_cast<uint16_t>(std::min(65535, tenths * 65536 / 10));
  if (row == kStart) {
    s.start = to < s.end ? to : static_cast<uint16_t>(s.end - 1);
  } else if (row == kEnd) {
    s.end = std::max<uint16_t>(tenths == 0 ? 1 : to, static_cast<uint16_t>(s.start + 1));
  } else if (row == kLoopStart) {
    s.loop = to;
  }
}

void SoundScreen::change(int row, int d, const ui::KeyAction& key) {
  const bool big = key.big;
  const int marker = markerStep(key);
  Studio::Edit e(studio_);
  Project& p = e.project();
  Track& t = p.tracks[studio_.track()];
  Sound& s = t.sound;
  auto step8 = [&](uint8_t v, int lo, int hi, int small, int large) {
    return static_cast<uint8_t>(clampInt(v + d * (big ? large : small), lo, hi));
  };
  auto step16 = [&](uint16_t v) {
    return static_cast<uint16_t>(clampInt(v + d * marker, 0, 65535));
  };
  auto stepDepth = [&](int8_t v) {
    return static_cast<int8_t>(clampInt(v + d * (big ? 10 : 1), -100, 100));
  };
  // Round an enum's values, either way.
  auto cycle = [&](auto v) {
    using E = decltype(v);
    const int count = static_cast<int>(E::kCount);
    return static_cast<E>(((static_cast<int>(v) + d) % count + count) % count);
  };
  switch (row) {
    case kPitch: s.pitch = static_cast<int8_t>(clampInt(s.pitch + d * (big ? 12 : 1), -24, 24)); break;
    case kFine: s.fine = static_cast<int8_t>(clampInt(s.fine + d * (big ? 10 : 1), -50, 50)); break;
    case kStart: s.start = step16(s.start); if (s.start >= s.end) s.start = static_cast<uint16_t>(s.end - 1); break;
    case kEnd: s.end = step16(s.end); if (s.end <= s.start) s.end = static_cast<uint16_t>(s.start + 1); break;
    case kLoop:
      s.loopMode = static_cast<LoopMode>(clampInt(static_cast<int>(s.loopMode) + d, 0,
                                                  static_cast<int>(LoopMode::kCount) - 1));
      break;
    case kLoopStart: s.loop = step16(s.loop); break;
    case kReverse: s.reverse = !s.reverse; break;
    case kGate: s.oneShot = !s.oneShot; break;
    case kAttack: s.attack = step8(s.attack, 0, 127, 2, 16); break;
    case kDecay: s.decay = step8(s.decay, 0, 127, 2, 16); break;
    case kSustain: s.sustain = step8(s.sustain, 0, 127, 4, 32); break;
    case kRelease: s.release = step8(s.release, 0, 127, 2, 16); break;
    case kFilter:
      s.filter = static_cast<FilterType>(clampInt(static_cast<int>(s.filter) + d, 0,
                                                  static_cast<int>(FilterType::kCount) - 1));
      break;
    case kCutoff: s.cutoff = step8(s.cutoff, 0, 127, 2, 16); break;
    case kResonance: s.resonance = step8(s.resonance, 0, 127, 4, 32); break;
    case kLevel: s.level = step8(s.level, 0, 127, 2, 16); break;
    case kDelay: s.delaySend = step8(s.delaySend, 0, 127, 4, 32); break;
    case kReverb: s.reverbSend = step8(s.reverbSend, 0, 127, 4, 32); break;
    case kChoke: s.choke = step8(s.choke, 0, 4, 1, 1); break;
    case kVoices: s.poly = step8(s.poly, 1, 4, 1, 1); break;
    case kNote: {
      const int note = p.trackNote(studio_.track());
      t.note = static_cast<uint8_t>(clampInt(note + d * (big ? 12 : 1), 1, 127));
      break;
    }
    case kLfoTarget: s.lfoTarget = cycle(s.lfoTarget); break;
    case kLfoShape: s.lfoShape = cycle(s.lfoShape); break;
    case kLfoRate: s.lfoRate = step8(s.lfoRate, 0, kLfoRates - 1, 1, 4); break;
    case kLfoTrigger: s.lfoTrigger = cycle(s.lfoTrigger); break;
    case kLfoDepth: s.lfoDepth = stepDepth(s.lfoDepth); break;
    case kFenvAmount: s.fenvAmount = stepDepth(s.fenvAmount); break;
    case kFenvDecay: s.fenvDecay = step8(s.fenvDecay, 1, 127, 2, 16); break;
    case kVelCutoff: s.velCutoff = stepDepth(s.velCutoff); break;
    case kTiltXTarget: s.tiltXTarget = cycle(s.tiltXTarget); break;
    case kTiltXDepth: s.tiltXDepth = stepDepth(s.tiltXDepth); break;
    case kTiltYTarget: s.tiltYTarget = cycle(s.tiltYTarget); break;
    case kTiltYDepth: s.tiltYDepth = stepDepth(s.tiltYDepth); break;
    default:
      break;
  }
}

bool SoundScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  build(rows);
  if (ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  const int side = sideOf(key);
  if (side != 0 && selected_ != kSample && selected_ != kCrop) {
    change(selected_, side, key);
    return true;
  }
  if (key.action == ui::Action::Enter) {
    if (selected_ == kSample) {
      app.setPage(kSamplesPage);
    } else if (selected_ == kReverse || selected_ == kGate) {
      change(selected_, 1, ui::KeyAction{});
    } else if (selected_ == kCrop) {
      const Sound& s = studio_.project().tracks[studio_.track()].sound;
      if (!studio_.sampleOf(studio_.track()).loaded()) {
        app.toast("No sample to crop");
      } else if (s.start == 0 && s.end == 65535) {
        app.toast("Move Start or End first");
      } else {
        app.confirm("Crop to a new sample?", this, kCrop);
      }
    }
    return true;
  }
  if (key.action == ui::Action::Char && key.pressed && editingMarker() && key.ch >= '0' &&
      key.ch <= '9') {
    jump(selected_, key.ch - '0');
    return true;
  }
  if (key.action == ui::Action::Char && key.pressed && editingMarker() && key.ch == 'z') {
    zoom_ = (zoom_ + 1) % 4;
    return true;
  }
  if (key.action == ui::Action::Char) {
    if (key.ch == 'a') {
      // Played while held, like a pad.
      if (key.pressed && !auditioning_) {
        auditioning_ = true;
        studio_.padOn(studio_.track());
      } else if (!key.pressed && auditioning_) {
        auditioning_ = false;
        studio_.padOff(studio_.track());
      }
      return true;
    }
    if (!key.pressed) return false;
    if (key.ch == '[' || key.ch == ']') {
      studio_.selectTrack((studio_.track() + (key.ch == '[' ? kTracks - 1 : 1)) % kTracks);
      return true;
    }
    if (key.ch == ' ') {
      studio_.togglePlay();
      return true;
    }
  }
  return false;
}

void SoundScreen::onHide(ui::App&) {
  if (auditioning_) studio_.padOff(studio_.track());
  auditioning_ = false;
}

void SoundScreen::tick(uint32_t, ui::App& app) {
  const char* notice = studio_.takeNotice();
  if (notice[0]) app.toast(notice, 2000);
}

void SoundScreen::onConfirm(int id, ui::App& app) {
  if (id != kCrop) return;
  if (studio_.crop()) {
    app.toast("Cropping");
  } else {
    app.toast(studio_.error()[0] ? studio_.error() : "Can't crop now", 2500);
  }
}

namespace {

// The loudest of a few dozen frames per column from `from` to `to`, which can run past the
// sample's ends: those columns are empty. In 1/128 of full scale. Returns the loudest.
int waveColumns(const SampleRef& sample, int64_t from, int64_t to, uint8_t* out, int columns) {
  int peak = 0;
  const int64_t span = to - from;
  FrameReader reader(sample);
  for (int c = 0; c < columns; ++c) {
    int64_t a = from + span * c / columns;
    int64_t b = from + span * (c + 1) / columns;
    if (b <= a) b = a + 1;
    if (a < 0) a = 0;
    if (b > static_cast<int64_t>(sample.frames)) b = sample.frames;
    int loud = 0;
    if (a < b) {
      const int64_t stride = std::max<int64_t>(1, (b - a) / 48);
      for (int64_t f = a; f < b; f += stride) {
        loud = std::max(loud, std::abs(static_cast<int>(reader.at(static_cast<uint32_t>(f)))));
      }
    }
    out[c] = static_cast<uint8_t>(std::min(255, loud >> 7));
    peak = std::max(peak, static_cast<int>(out[c]));
  }
  return peak;
}

}  // namespace

void SoundScreen::drawWave(Canvas& canvas, const ui::Rect& r) {
  canvas.fillRect(r, ui::kBlack);
  const SampleRef sample = studio_.sampleOf(studio_.track());
  if (!sample.loaded() || sample.frames < 2) {
    canvas.text(r, studio_.project().tracks[studio_.track()].sound.sample == kNoSample
                       ? "No sample: Enter picks one"
                       : "Not loaded yet",
                ui::kLine, Font::Small, Align::Center);
    return;
  }
  const Sound& s = studio_.project().tracks[studio_.track()].sound;
  const int columns = std::min(r.w, static_cast<int>(sizeof(wave_)));
  const uint64_t frames = sample.frames;
  const uint32_t startF = static_cast<uint32_t>(frames * s.start / 65536);
  const uint32_t endF = static_cast<uint32_t>(frames * s.end / 65536);
  const uint32_t loopF = startF + static_cast<uint32_t>(static_cast<uint64_t>(endF - startF) *
                                                        s.loop / 65536);
  // The whole sample, worked out again only when it changes. Its loudest column sets the
  // height for every view, zoomed or not, so a quiet tail looks quiet.
  const void* of = sample.data ? static_cast<const void*>(sample.data) : sample.blocks;
  if (of != waveOf_ || sample.frames != waveFrames_) {
    waveOf_ = of;
    waveFrames_ = sample.frames;
    wavePeak_ = std::max(1, waveColumns(sample, 0, sample.frames, wave_, columns));
  }

  // Zoomed in with z: the marker stays in the middle, with 1/4, 1/16 or 1/64 of the sample
  // around it (never under 64 frames). Past the sample's ends is empty.
  int64_t from = 0;
  int64_t to = sample.frames;
  const bool onMarker = editingMarker();
  const uint32_t marker =
      selected_ == kStart ? startF : (selected_ == kEnd ? endF : (selected_ == kLoopStart ? loopF : 0));
  const bool zoom = onMarker && zoom_ > 0;
  uint8_t zoomed[sizeof(wave_)];
  const uint8_t* wave = wave_;
  if (zoom) {
    const int64_t window = std::max<int64_t>(sample.frames >> (2 * zoom_), 64);
    if (window < static_cast<int64_t>(sample.frames)) {
      from = static_cast<int64_t>(marker) - window / 2;
      to = from + window;
      waveColumns(sample, from, to, zoomed, columns);
      wave = zoomed;
    }
  }
  const int64_t span = to - from;
  // Frame to x, or -1 off the box.
  auto xOf = [&](uint32_t f) {
    const int64_t at = static_cast<int64_t>(f);
    if (at < from || at > to) return -1;
    return r.x + static_cast<int>(std::min<int64_t>(columns - 1, (at - from) * columns / span));
  };
  const int mid = r.y + r.h / 2;
  for (int c = 0; c < columns; ++c) {
    const int64_t f = from + span * c / columns;
    if (f < 0 || f >= static_cast<int64_t>(sample.frames)) continue;
    const int h = std::min(r.h / 2 - 1, wave[c] * (r.h / 2 - 1) / wavePeak_);
    const bool inside = f >= startF && f <= endF;
    canvas.vline(r.x + c, mid - h, 2 * h + 1, inside ? ui::kInfo : ui::kInfoDim);
  }
  const int startX = xOf(startF);
  const int endX = xOf(endF);
  if (startX >= 0) canvas.vline(startX, r.y, r.h, ui::kAccent);
  if (endX >= 0) canvas.vline(endX, r.y, r.h, ui::kAccent);
  if (s.loopMode != LoopMode::Off) {
    const int loopX = xOf(loopF);
    if (loopX >= 0) {
      for (int y = r.y; y < r.bottom(); y += 3) canvas.pixel(loopX, y, ui::kWarn);
    }
  }
  if (s.reverse) canvas.text(r.x + 2, r.y + 1, "<", ui::kWarn);
  if (onMarker) {
    // Where the marker is, in seconds, and how far in it's zoomed.
    char text[24];
    const uint32_t ms = static_cast<uint32_t>(static_cast<uint64_t>(marker) * 1000 / sample.rate);
    std::snprintf(text, sizeof(text), "%lu.%03lus", static_cast<unsigned long>(ms / 1000),
                  static_cast<unsigned long>(ms % 1000));
    const int w = Canvas::textWidth(text, Font::Small);
    canvas.fillRect(r.right() - w - 3, r.y, w + 3, 9, ui::kBlack);
    canvas.text(r.right() - w - 1, r.y + 1, text, ui::kAccent);
    if (zoom) {
      std::snprintf(text, sizeof(text), "x%d", 1 << (2 * zoom_));
    } else {
      std::snprintf(text, sizeof(text), "z zooms");
    }
    canvas.fillRect(r.x, r.bottom() - 9, Canvas::textWidth(text, Font::Small) + 3, 9, ui::kBlack);
    canvas.text(r.x + 1, r.bottom() - 8, text, ui::kTextDim);
  }
}

void SoundScreen::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  char text[40];
  char name[24];
  studio_.sampleName(studio_.track(), name, sizeof(name));
  std::snprintf(text, sizeof(text), "T%d", studio_.track() + 1);
  canvas.text(ui::kMargin, body.y + 2, text, ui::kAccent);
  canvas.text(ui::kMargin + 20, body.y + 2, name, ui::kText, Font::Small, 150);
  const SampleRef sample = studio_.sampleOf(studio_.track());
  if (sample.loaded()) {
    char len[16];
    const uint32_t ms = static_cast<uint32_t>(static_cast<uint64_t>(sample.frames) * 1000 / sample.rate);
    std::snprintf(len, sizeof(len), "%lu.%02lus %dk", static_cast<unsigned long>(ms / 1000),
                  static_cast<unsigned long>(ms % 1000 / 10), sample.rate / 1000);
    const int w = Canvas::textWidth(len, Font::Small);
    canvas.text(Canvas::kWidth - ui::kMargin - w, body.y + 2, len, ui::kTextDim);
  }
  drawWave(canvas, {ui::kMargin, body.y + 12, Canvas::kWidth - 2 * ui::kMargin, 30});
  ui::ListRow rows[kRowCount];
  build(rows);
  ui::drawList(canvas, {body.x + 2, body.y + 44, body.w - 4, body.h - 44}, rows, kRowCount,
               selected_, scroll_);
}

// ---- Mixer ----

void MixerScreen::build(ui::ListRow* rows) {
  const Mix& m = studio_.project().mix;
  for (int i = 0; i < kRowCount; ++i) rows[i] = ui::ListRow{};
  rows[kFaders].label = "";
  rows[kFaders].info = false;
  auto pct = [&](int row, const char* label, uint8_t v) {
    rows[row].label = label;
    percent(rows[row].value, sizeof(rows[row].value), v);
    rows[row].bar = static_cast<float>(v) / 127.0f;
  };
  pct(kMaster, "Master", m.master);
  rows[kDelayTime].label = "Delay time";
  std::snprintf(rows[kDelayTime].value, sizeof(rows[0].value), "%s", delaySyncName(m.delaySync));
  pct(kFeedback, "Feedback", m.delayFeedback);
  pct(kTone, "Delay tone", m.delayTone);
  pct(kDelayReturn, "Delay level", m.delayReturn);
  pct(kSize, "Reverb size", m.reverbSize);
  pct(kDecay, "Reverb decay", m.reverbDecay);
  pct(kDamping, "Damping", m.reverbDamp);
  pct(kReverbReturn, "Reverb level", m.reverbReturn);
  pct(kDrive, "Drive", m.drive);
  pct(kGrit, "Grit", m.grit);
}

bool MixerScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  (void)app;
  if (key.action == ui::Action::Up || key.action == ui::Action::Down) {
    selected_ = clampInt(selected_ + (key.action == ui::Action::Up ? -1 : 1), 0, kRowCount - 1);
    return true;
  }
  const int t = studio_.track();
  if (selected_ == kFaders) {
    if (key.action == ui::Action::Left || key.action == ui::Action::Right) {
      studio_.selectTrack((t + (key.action == ui::Action::Left ? kTracks - 1 : 1)) % kTracks);
      return true;
    }
    const int d = directionOf(key);
    if (d != 0) {
      Studio::Edit e(studio_);
      uint8_t& level = e.project().tracks[t].sound.level;
      level = static_cast<uint8_t>(clampInt(level + d * (key.big ? 16 : 4), 0, 127));
      return true;
    }
    if (isChar(key, 'm')) {
      studio_.toggleMute(t);
      return true;
    }
    if (isChar(key, 's')) {
      studio_.toggleSolo(t);
      return true;
    }
  } else {
    const int d = sideOf(key);
    if (d != 0) {
      Studio::Edit e(studio_);
      Mix& m = e.project().mix;
      auto bump = [&](uint8_t& v) {
        v = static_cast<uint8_t>(clampInt(v + d * (key.big ? 16 : 4), 0, 127));
      };
      switch (selected_) {
        case kMaster: bump(m.master); break;
        case kDelayTime: m.delaySync = static_cast<uint8_t>(clampInt(m.delaySync + d, 0, kDelaySyncs - 1)); break;
        case kFeedback: bump(m.delayFeedback); break;
        case kTone: bump(m.delayTone); break;
        case kDelayReturn: bump(m.delayReturn); break;
        case kSize: bump(m.reverbSize); break;
        case kDecay: bump(m.reverbDecay); break;
        case kDamping: bump(m.reverbDamp); break;
        case kReverbReturn: bump(m.reverbReturn); break;
        case kDrive: bump(m.drive); break;
        case kGrit: bump(m.grit); break;
        default: break;
      }
      return true;
    }
  }
  if (isChar(key, ' ')) {
    studio_.togglePlay();
    return true;
  }
  return false;
}

void MixerScreen::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  const Project& p = studio_.project();
  bool anySolo = false;
  for (const Track& t : p.tracks) anySolo = anySolo || t.solo;
  const int colW = (Canvas::kWidth - 2 * ui::kMargin) / kTracks;
  const int top = body.y + 3;
  const int faderH = 36;
  const bool focus = selected_ == kFaders;
  for (int t = 0; t < kTracks; ++t) {
    const Track& track = p.tracks[t];
    const int x = ui::kMargin + t * colW;
    const bool audible = !track.muted && (!anySolo || track.solo);
    const bool sel = t == studio_.track();
    if (sel) canvas.fillRect(x, top - 2, colW, faderH + 14, focus ? ui::kPanelHi : ui::kPanel);
    canvas.fillRect(x + colW / 2 - 2, top, 4, faderH, ui::kBlack);
    const int h = faderH * track.sound.level / 127;
    canvas.fillRect(x + colW / 2 - 2, top + faderH - h, 4, h,
                    audible ? (sel ? ui::kAccent : ui::kInfo) : ui::kLine);
    char n[4];
    std::snprintf(n, sizeof(n), "%d", t + 1);
    canvas.text({x, top + faderH + 2, colW, 9}, n,
                track.solo ? ui::kWarn : (track.muted ? ui::kBad : ui::kTextDim), Font::Small,
                Align::Center);
  }
  ui::ListRow rows[kRowCount];
  build(rows);
  // The list is everything after the faders; keep the selection at least on its first row.
  const int listSel = std::max(1, selected_) - 1;
  ui::drawList(canvas, {body.x + 2, top + faderH + 13, body.w - 4, body.bottom() - (top + faderH + 13)},
               rows + 1, kRowCount - 1, focus ? -1 : listSel, scroll_);
}

// ---- Project ----

void ProjectListScreen::refresh() {
  count_ = studio_.backend().listProjects(files_, kMax);
  selected_ = 0;
  scroll_ = 0;
}

bool ProjectListScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  if (count_ <= 0) return false;
  if (key.action == ui::Action::Up || key.action == ui::Action::Down) {
    selected_ = clampInt(selected_ + (key.action == ui::Action::Up ? -1 : 1), 0, count_ - 1);
    return true;
  }
  if (key.action == ui::Action::Enter) {
    char name[kProjectNameLength];
    std::snprintf(name, sizeof(name), "%s", files_[selected_].name);
    if (studio_.load(name)) {
      char text[40];
      std::snprintf(text, sizeof(text), "Opened %s", name);
      app.toast(text);
      app.pop();
    } else {
      app.toast(studio_.error(), 2500);
    }
    return true;
  }
  return false;
}

void ProjectListScreen::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  if (count_ < 0) {
    canvas.text({body.x, body.y + 30, body.w, 12},
                studio_.backend().sdReady() ? "No projects saved yet" : "No SD card",
                ui::kTextDim, Font::Small, Align::Center);
    return;
  }
  if (count_ == 0) {
    canvas.text({body.x, body.y + 30, body.w, 12}, "No projects saved yet", ui::kTextDim,
                Font::Small, Align::Center);
    return;
  }
  ui::ListRow rows[kMax];
  for (int i = 0; i < count_; ++i) {
    rows[i] = ui::ListRow{};
    rows[i].label = files_[i].name;
    rows[i].opens = true;
    if (std::strcmp(files_[i].name, studio_.name()) == 0) {
      std::snprintf(rows[i].value, sizeof(rows[i].value), "open now");
      rows[i].valueColor = ui::kGood;
    }
  }
  ui::drawList(canvas, body.inset(2), rows, count_, selected_, scroll_);
}

void ProjectScreen::build(ui::ListRow* rows) {
  const Project& p = studio_.project();
  for (int i = 0; i < kRowCount; ++i) rows[i] = ui::ListRow{};
  rows[kName].label = "Project";
  std::snprintf(rows[kName].value, sizeof(rows[0].value), "%s%s",
                studio_.name()[0] ? studio_.name() : "not saved", studio_.dirty() ? " *" : "");
  rows[kName].info = true;
  rows[kName].valueColor = studio_.name()[0] ? ui::kText : ui::kTextDim;
  rows[kTempo].label = "Tempo";
  std::snprintf(rows[kTempo].value, sizeof(rows[0].value), "%lu.%lu BPM",
                static_cast<unsigned long>(p.bpmHundredths / 100),
                static_cast<unsigned long>(p.bpmHundredths % 100 / 10));
  if (p.externalClock) rows[kTempo].valueColor = ui::kLine;
  rows[kSwing].label = "Swing";
  std::snprintf(rows[kSwing].value, sizeof(rows[0].value), "%d%%", p.swing);
  rows[kClock].label = "Clock";
  std::snprintf(rows[kClock].value, sizeof(rows[0].value), "%s",
                p.externalClock ? "MIDI in" : "Its own");
  rows[kChannel].label = "Drum channel";
  std::snprintf(rows[kChannel].value, sizeof(rows[0].value), "%d", p.midiChannel + 1);
  rows[kPattern].label = "Pattern";
  std::snprintf(rows[kPattern].value, sizeof(rows[0].value), "%d", studio_.pattern() + 1);
  rows[kChain].label = "Chain";
  if (p.chainLength == 0) {
    std::snprintf(rows[kChain].value, sizeof(rows[0].value), "off");
    rows[kChain].valueColor = ui::kTextDim;
  } else {
    int n = 0;
    for (int i = 0; i < p.chainLength && n < 24; ++i) {
      for (int r = 0; r < p.chain[i].repeats && n < 24; ++r) {
        n += std::snprintf(rows[kChain].value + n, sizeof(rows[0].value) - n, "%s%d", n ? " " : "",
                           p.chain[i].pattern + 1);
      }
    }
  }
  rows[kChain].opens = true;
  rows[kCopy].label = "Copy pattern to";
  rows[kCopy].opens = true;
  rows[kClear].label = "Clear pattern";
  rows[kClear].opens = true;
  rows[kSave].label = "Save";
  rows[kSave].opens = true;
  rows[kSaveAs].label = "Save as";
  rows[kSaveAs].opens = true;
  rows[kOpen].label = "Open";
  rows[kOpen].opens = true;
  rows[kNew].label = "New project";
  rows[kNew].opens = true;
  rows[kShakeTrack].label = "Shake plays";
  if (p.mix.shakeTrack == 0) {
    std::snprintf(rows[kShakeTrack].value, sizeof(rows[0].value), "nothing");
    rows[kShakeTrack].valueColor = ui::kTextDim;
  } else {
    std::snprintf(rows[kShakeTrack].value, sizeof(rows[0].value), "track %d", p.mix.shakeTrack);
  }
  rows[kShakeRepeats].label = "  Times";
  std::snprintf(rows[kShakeRepeats].value, sizeof(rows[0].value), "%d, 1/16 apart",
                p.mix.shakeRepeats);
  if (p.mix.shakeTrack == 0) rows[kShakeRepeats].valueColor = ui::kLine;
}

bool ProjectScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  build(rows);
  if (ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  const int d = sideOf(key);
  if (d != 0) {
    if (selected_ == kPattern) {
      studio_.queuePattern((studio_.pattern() + d + kPatterns) % kPatterns);
      return true;
    }
    Studio::Edit e(studio_);
    Project& p = e.project();
    switch (selected_) {
      case kTempo:
        p.bpmHundredths = static_cast<uint32_t>(
            clampInt(static_cast<int>(p.bpmHundredths) + d * (key.big ? 1000 : 100), 2000, 30000));
        break;
      case kSwing:
        p.swing = static_cast<uint8_t>(clampInt(p.swing + d * (key.big ? 5 : 1), 50, 75));
        break;
      case kClock:
        p.externalClock = !p.externalClock;
        break;
      case kChannel:
        p.midiChannel = static_cast<uint8_t>((p.midiChannel + d + 16) % 16);
        break;
      case kShakeTrack:
        p.mix.shakeTrack = static_cast<uint8_t>((p.mix.shakeTrack + d + kTracks + 1) % (kTracks + 1));
        break;
      case kShakeRepeats:
        p.mix.shakeRepeats = static_cast<uint8_t>(clampInt(p.mix.shakeRepeats + d, 1, kMaxShakeRepeats));
        break;
      default:
        break;
    }
    return true;
  }
  if (key.action == ui::Action::Char && key.pressed && key.ch == 't' && selected_ == kTempo) {
    studio_.tap();
    return true;
  }
  if (key.action != ui::Action::Enter) return false;
  switch (selected_) {
    case kTempo:
      studio_.tap();
      break;
    case kClock: {
      Studio::Edit e(studio_);
      e.project().externalClock = !e.project().externalClock;
      break;
    }
    case kChain: {
      char current[48] = "";
      build(rows);
      if (studio_.project().chainLength) std::snprintf(current, sizeof(current), "%s", rows[kChain].value);
      app.editText("Patterns in order", current, this, kChain, 40);
      break;
    }
    case kCopy:
      app.editText("Copy to pattern", "", this, kCopy, 2);
      break;
    case kClear:
      app.confirm("Clear this whole pattern?", this, kClear);
      break;
    case kSave:
      if (studio_.name()[0]) {
        app.toast(studio_.save(studio_.name()) ? "Saved" : studio_.error());
      } else {
        app.editText("Save as", "", this, kSaveAs, kProjectNameLength - 1);
      }
      break;
    case kSaveAs:
      app.editText("Save as", studio_.name(), this, kSaveAs, kProjectNameLength - 1);
      break;
    case kOpen:
      list_.refresh();
      app.push(&list_);
      break;
    case kNew:
      app.confirm("Start a new project?", this, kNew);
      break;
    default:
      break;
  }
  return true;
}

void ProjectScreen::onConfirm(int id, ui::App& app) {
  if (id == kNew) {
    studio_.newProject();
    app.toast("New project");
  } else if (id == kClear) {
    Studio::Edit e(studio_);
    e.project().steps.clearPattern(studio_.pattern());
    e.project().locks.clearPattern(studio_.pattern());
  }
}

void ProjectScreen::onText(int id, const char* text, ui::App& app) {
  if (id == kSaveAs) {
    // File names: letters, numbers, spaces and a few marks.
    char name[kProjectNameLength];
    int n = 0;
    for (int i = 0; text[i] && n < kProjectNameLength - 1; ++i) {
      const char c = text[i];
      const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                      c == ' ' || c == '-' || c == '_';
      if (ok) name[n++] = c;
    }
    name[n] = '\0';
    if (n == 0) {
      app.toast("Needs a name");
      return;
    }
    app.toast(studio_.save(name) ? "Saved" : studio_.error());
  } else if (id == kChain) {
    Studio::Edit e(studio_);
    Project& p = e.project();
    p.chainLength = 0;
    // "1 1 2 3": each number a pattern; the same one twice in a row plays it twice.
    const char* s = text;
    while (*s && p.chainLength < kChainLength) {
      while (*s == ' ' || *s == ',') ++s;
      if (*s < '0' || *s > '9') {
        if (*s) ++s;
        continue;
      }
      const int n = std::atoi(s);
      while (*s >= '0' && *s <= '9') ++s;
      if (n < 1 || n > kPatterns) continue;
      const uint8_t pattern = static_cast<uint8_t>(n - 1);
      if (p.chainLength > 0 && p.chain[p.chainLength - 1].pattern == pattern &&
          p.chain[p.chainLength - 1].repeats < 16) {
        ++p.chain[p.chainLength - 1].repeats;
      } else {
        p.chain[p.chainLength++] = ChainEntry{pattern, 1};
      }
    }
    app.toast(p.chainLength ? "Chain set: plays from the start" : "Chain off");
  } else if (id == kCopy) {
    const int n = std::atoi(text);
    if (n < 1 || n > kPatterns) {
      app.toast("Pattern 1 to 16");
      return;
    }
    studio_.copyPatternTo(n - 1);
    app.toast("Copied");
  }
}

void ProjectScreen::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  ui::ListRow rows[kRowCount];
  build(rows);
  ui::drawList(canvas, body.inset(2), rows, kRowCount, selected_, scroll_);
}

}  // namespace sistra
