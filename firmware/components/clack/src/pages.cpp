#include "clack/pages.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "clack/kits.h"
#include "clack/shade.h"
#include "ui/theme.h"

namespace clack {
namespace {

using ui::Align;
using ui::Canvas;
using ui::Font;

constexpr uint32_t kFlashMs = 90;
constexpr uint32_t kLevelMs = 1200;

int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

bool isDelete(const ui::KeyAction& key) {
  return key.action == ui::Action::Back && key.ch == ui::kKeyDelete;
}

int sideOf(const ui::KeyAction& key) {
  if (key.action == ui::Action::Inc || key.action == ui::Action::Right) return 1;
  if (key.action == ui::Action::Dec || key.action == ui::Action::Left) return -1;
  return 0;
}

void send(const Desk& desk, Command::Type type, int index = 0) {
  Command c;
  c.type = type;
  c.index = static_cast<uint8_t>(index);
  desk.board.send(c);
}

void flip(Desk& desk, SongParam p) { desk.params.set(p, desk.params.get(p) ? 0 : 1); }
void flip(Desk& desk, int loop, LoopParam p) {
  desk.params.set(loop, p, desk.params.get(loop, p) ? 0 : 1);
}

const char* shortGrid(int grid) {
  static constexpr const char* kNames[] = {"1/4", "1/8", "1/8t", "1/16", "1/16t", "1/32"};
  return kNames[grid < 0 || grid > 5 ? 3 : grid];
}

// The keys that do the same wherever the pads play.
bool sharedKey(Desk& desk, const ui::KeyAction& key, ui::App& app) {
  if (key.action != ui::Action::Char || !key.pressed) return false;
  if (key.ch >= '1' && key.ch < '1' + kLoops && (key.fn || key.shift)) {
    flip(desk, key.ch - '1', key.fn ? LoopParam::Solo : LoopParam::Mute);
    return true;
  }
  if (key.fn) {
    if (key.ch != 'q') return false;
    flip(desk, SongParam::Quantize);
    char text[32];
    std::snprintf(text, sizeof(text), desk.params.get(SongParam::Quantize) ? "quantize %s" : "quantize off",
                  shortGrid(desk.params.get(SongParam::Grid)));
    app.toast(text);
    return true;
  }
  const int loop = desk.looper.selected();
  switch (key.ch) {
    case '[':
    case ']': {
      const int kit = desk.params.get(loop, LoopParam::Kit);
      desk.params.set(loop, LoopParam::Kit, (kit + (key.ch == ']' ? 1 : kKits - 1)) % kKits);
      return true;
    }
    case '\\':
      flip(desk, SongParam::Pitched);
      app.toast(desk.params.get(SongParam::Pitched) ? "pads play the last sound up a scale"
                                                    : "pads play the kit");
      return true;
    case '9':
      flip(desk, SongParam::Metronome);
      app.toast(desk.params.get(SongParam::Metronome) ? "metronome on" : "metronome off");
      return true;
    default:
      return false;
  }
}

const char* wordFor(const Desk& desk, int loop) {
  switch (desk.looper.state(loop)) {
    case LoopState::Empty: return "";
    case LoopState::Armed: return "arm";
    case LoopState::Recording: return "rec";
    case LoopState::Overdub: return "dub";
    case LoopState::Playing: break;
  }
  return desk.params.get(loop, LoopParam::Mute) ? "mute" : "";
}

// A box with a word in it, ending at `right`. Returns where it starts.
int pill(Canvas& canvas, int right, int y, const char* text, bool lit) {
  const int w = Canvas::textWidth(text, Font::Small) + 6;
  const ui::Rect r{right - w, y, w, 11};
  canvas.fillRect(r, lit ? ui::kAccent : ui::kPanel);
  canvas.text(r, text, lit ? ui::kBlack : ui::kTextDim, Font::Small, Align::Center);
  return r.x;
}

// A ring's edge, worked out once: how much of each pixel a thin one covers and a thick one,
// in quarters of 60.
constexpr int kRingRadius = 19;
constexpr int kRingSize = 2 * kRingRadius + 5;
struct RingMask {
  uint8_t thin[kRingSize][kRingSize];
  uint8_t thick[kRingSize][kRingSize];
  RingMask() {
    for (int y = 0; y < kRingSize; ++y) {
      for (int x = 0; x < kRingSize; ++x) {
        const float dx = static_cast<float>(x - kRingSize / 2);
        const float dy = static_cast<float>(y - kRingSize / 2);
        const float off = std::fabs(std::sqrt(dx * dx + dy * dy) - static_cast<float>(kRingRadius));
        const auto cover = [off](float half) {
          return static_cast<uint8_t>(std::fmax(0.0f, std::fmin(1.0f, 0.5f + half - off)) * 60.0f);
        };
        thin[y][x] = cover(0.5f);
        thick[y][x] = cover(1.25f);
      }
    }
  }
};

void ring(Canvas& canvas, int cx, int cy, bool thick, uint8_t color) {
  static const RingMask mask;
  const auto& cover = thick ? mask.thick : mask.thin;
  for (int y = 0; y < kRingSize; ++y) {
    for (int x = 0; x < kRingSize; ++x) {
      if (cover[y][x]) {
        shadePixel(canvas, cx + x - kRingSize / 2, cy + y - kRingSize / 2,
                   static_cast<float>(cover[y][x]) * (1.0f / 60.0f), color);
      }
    }
  }
}

}  // namespace

// ---- Loops ----

bool LoopsPage::onKey(const ui::KeyAction& key, ui::App& app) {
  const int loop = desk_.looper.selected();
  if (isDelete(key)) {
    send(desk_, key.fn ? Command::Clear : Command::Undo);
    return true;
  }
  switch (key.action) {
    case ui::Action::Inc:
    case ui::Action::Dec: {
      const ui::Action up = ui::Action::Inc;
      const ParamInfo& i = info(LoopParam::Level);
      const int by = key.big ? i.big : i.step;
      desk_.params.set(loop, LoopParam::Level,
                       desk_.params.get(loop, LoopParam::Level) + (key.action == up ? by : -by));
      levelUntil_ = app.now() + kLevelMs;
      return true;
    }
    // Fn and the arrows: along a row of rings, or to the other row.
    case ui::Action::Left:
      send(desk_, Command::Select, (loop + kLoops - 1) % kLoops);
      return true;
    case ui::Action::Right:
      send(desk_, Command::Select, (loop + 1) % kLoops);
      return true;
    case ui::Action::Up:
    case ui::Action::Down:
      send(desk_, Command::Select, (loop + kLoops / 2) % kLoops);
      return true;
    case ui::Action::Enter:
      app.setPage(kLoopPage);
      return true;
    default:
      return sharedKey(desk_, key, app);
  }
}

void LoopsPage::drawStrip(Canvas& canvas, const ui::Rect& r, ui::App& app) {
  const Looper& looper = desk_.looper;
  const Params& params = desk_.params;
  const int loop = looper.selected();
  const int y = r.y + 2;
  const bool playing = looper.playing();
  const ui::Rect badge{ui::kMargin, y, 30, 11};
  canvas.fillRect(badge, playing ? ui::kAccent : ui::kPanelHi);
  canvas.text(badge, playing ? "play" : "stop", playing ? ui::kBlack : ui::kTextDim, Font::Small,
              Align::Center);
  int x = badge.right() + 5;

  if (static_cast<int32_t>(levelUntil_ - app.now()) > 0) {
    char text[24];
    const int level = params.get(loop, LoopParam::Level);
    std::snprintf(text, sizeof(text), "loop %d volume", loop + 1);
    x += canvas.text(x, y + 2, text, ui::kText) + 4;
    std::snprintf(text, sizeof(text), "%d%%", level);
    const int right = Canvas::kWidth - ui::kMargin;
    canvas.text({right - 24, y, 24, 11}, text, ui::kText, Font::Small, Align::Right);
    ui::drawBar(canvas, {x, y + 4, right - 30 - x, 4}, static_cast<float>(level) / 100.0f,
                ui::kAccent, ui::kLine);
    return;
  }

  if (looper.hasTempo()) {
    char bpm[16];
    format(SongParam::Tempo, params.get(SongParam::Tempo), bpm, sizeof(bpm));
    x += canvas.text(x, y + 2, bpm, ui::kText) + 5;
  } else {
    x += canvas.text(x, y + 2, "no tempo", ui::kTextDim) + 5;
  }

  // From the right: the kit, then whatever's switched on.
  static constexpr const char* kPunches[] = {"", "stutter", "tape stop", "reverse", "half speed"};
  int right = Canvas::kWidth - ui::kMargin;
  const char* kitName = kit(params.get(loop, LoopParam::Kit)).name;
  right -= Canvas::textWidth(kitName, Font::Small);
  canvas.text(right, y + 2, kitName, ui::kText);
  right -= 5;
  if (looper.punch() != Punch::None) {
    right = pill(canvas, right, y, kPunches[static_cast<int>(looper.punch())], true) - 3;
  } else {
    if (params.get(SongParam::Pitched)) right = pill(canvas, right, y, "pitch", false) - 3;
    if (params.get(SongParam::Quantize)) {
      right = pill(canvas, right, y, shortGrid(params.get(SongParam::Grid)), false) - 3;
    }
  }
  // The beats of the bar, if there's room.
  const int beats = params.get(SongParam::BeatsPerBar);
  if (looper.hasTempo() && x + beats * 6 <= right) {
    for (int i = 0; i < beats; ++i) {
      canvas.fillRect(x + i * 6, y + 4, 4, 4, playing && i == looper.beat() ? ui::kAccent : ui::kLine);
    }
  }
}

void LoopsPage::drawRing(Canvas& canvas, const ui::Rect& cell, int loop, ui::App& app) {
  const Looper& looper = desk_.looper;
  const Params& params = desk_.params;
  const LoopState state = looper.state(loop);
  const bool filled = state == LoopState::Playing || state == LoopState::Overdub;
  const bool audible = params.audible(loop);
  const bool solo = params.get(loop, LoopParam::Solo) != 0;
  const bool blink = (app.now() / 250) % 2 == 0;
  const int cx = cell.x + cell.w / 2;
  const int cy = cell.y + cell.h / 2 + 1;

  const uint32_t strikes = looper.strikes(loop);
  if (strikes != seenStrikes_[loop]) {
    seenStrikes_[loop] = strikes;
    flashUntil_[loop] = app.now() + kFlashMs;
  }
  const bool flash = static_cast<int32_t>(flashUntil_[loop] - app.now()) > 0;

  uint8_t edge = ui::kLine;
  bool thick = false;
  if (state == LoopState::Recording) {
    edge = blink ? ui::kText : ui::kTextDim;
    thick = true;
  } else if (state == LoopState::Armed) {
    edge = blink ? ui::kText : ui::kLine;
  } else if (filled && audible) {
    edge = flash ? ui::kText : ui::kTextDim;
    thick = state == LoopState::Overdub;
  }
  if (flash && !filled) edge = ui::kText;
  ring(canvas, cx, cy, thick, edge);

  // The needle, and the hits going by it.
  const uint64_t marks = looper.marks(loop);
  if (filled) {
    canvas.vline(cx, cy - kRingRadius - 3, 3, audible ? ui::kText : ui::kTextDim);
    const float phase = looper.phase(loop);
    for (int m = 0; m < Looper::kMarks; ++m) {
      if (!(marks >> m & 1)) continue;
      const float at = (phase - static_cast<float>(m) * (1.0f / Looper::kMarks)) * 6.2831853f;
      const int px = cx + static_cast<int>(std::lround(std::sin(at) * static_cast<float>(kRingRadius)));
      const int py = cy - static_cast<int>(std::lround(std::cos(at) * static_cast<float>(kRingRadius)));
      canvas.fillRect(px - 1, py - 1, 3, 3, audible ? ui::kText : ui::kTextDim);
    }
  }

  const char* word = wordFor(desk_, loop);
  if (!word[0] && filled && !audible) word = "off";  // another loop is soloed
  const char number[2] = {static_cast<char>('1' + loop), '\0'};
  const int top = word[0] ? cy - 11 : cy - 7;
  const uint8_t ink = filled || state == LoopState::Recording ? (audible ? ui::kText : ui::kTextDim)
                                                              : ui::kTextDim;
  if (solo) canvas.fillRect(cx - 8, top - 2, 17, 18, ui::kAccent);
  canvas.text(cx - 4, top, number, solo ? ui::kBlack : ink, Font::Medium);
  if (word[0]) {
    const bool live = state == LoopState::Recording || state == LoopState::Overdub;
    canvas.text({cx - 14, cy + 7, 29, 8}, word,
                live ? (blink ? ui::kText : ui::kLine) : ui::kTextDim, Font::Small, Align::Center);
  }
}

void LoopsPage::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  constexpr int kStrip = 16;
  drawStrip(canvas, {0, body.y, body.w, kStrip}, app);
  const int cellW = Canvas::kWidth / (kLoops / 2);
  const int cellH = (body.h - kStrip) / 2;
  for (int l = 0; l < kLoops; ++l) {
    const ui::Rect cell{(l % (kLoops / 2)) * cellW, body.y + kStrip + l / (kLoops / 2) * cellH, cellW,
                        cellH};
    if (l == desk_.looper.selected()) canvas.rect(cell.x + 4, cell.y, cell.w - 8, cell.h - 1, ui::kTextDim);
    drawRing(canvas, cell, l, app);
  }
}

// ---- Settings in a list ----

bool SettingsPage::matters(const Item& i) const {
  if (i.kind != Item::OfLoop) return true;
  const int loop = desk_.looper.selected();
  const LoopParam p = static_cast<LoopParam>(i.id);
  if (p == LoopParam::Cutoff || p == LoopParam::Resonance) {
    return desk_.params.get(loop, LoopParam::Filter) != 0;
  }
  if (p == LoopParam::RingNote || p == LoopParam::RingDecay) {
    return desk_.params.get(loop, LoopParam::Ring) != 0;
  }
  return true;
}

void SettingsPage::build(ui::ListRow* rows) {
  const int loop = desk_.looper.selected();
  for (int r = 0; r < count_; ++r) {
    const Item& i = items_[r];
    ui::ListRow& row = rows[r];
    row = ui::ListRow{};
    if (i.kind == Item::Does) {
      row.label = i.label;
      row.opens = true;
      describe(i.id, row);
      continue;
    }
    const bool ofLoop = i.kind == Item::OfLoop;
    const ParamInfo& about = ofLoop ? info(static_cast<LoopParam>(i.id)) : info(static_cast<SongParam>(i.id));
    const int v = ofLoop ? desk_.params.get(loop, static_cast<LoopParam>(i.id))
                         : desk_.params.get(static_cast<SongParam>(i.id));
    row.label = i.label ? i.label : about.label;
    if (ofLoop) {
      format(static_cast<LoopParam>(i.id), v, row.value, sizeof(row.value));
    } else {
      format(static_cast<SongParam>(i.id), v, row.value, sizeof(row.value));
    }
    if (about.min == 0 && about.max == 100) row.bar = static_cast<float>(v) / 100.0f;
    // Off, or doing nothing as things are.
    if (!matters(i) || (about.names && std::strcmp(row.value, "off") == 0)) row.valueColor = ui::kTextDim;
  }
}

void SettingsPage::change(int direction, bool big, bool wrap) {
  const Item& i = items_[selected_];
  if (i.kind == Item::Does) return;
  const bool ofLoop = i.kind == Item::OfLoop;
  const LoopParam lp = static_cast<LoopParam>(i.id);
  const SongParam sp = static_cast<SongParam>(i.id);
  const ParamInfo& about = ofLoop ? info(lp) : info(sp);
  const int loop = desk_.looper.selected();
  int v = (ofLoop ? desk_.params.get(loop, lp) : desk_.params.get(sp)) +
          direction * (big ? about.big : about.step);
  if (wrap && v > about.max) v = about.min;
  if (ofLoop) {
    desk_.params.set(loop, lp, v);
  } else {
    desk_.params.set(sp, v);
  }
}

bool SettingsPage::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kMaxItems];
  build(rows);
  if (ui::moveSelection(key, rows, count_, selected_)) return true;
  if (const int side = sideOf(key)) {
    change(side, key.big, false);
    return true;
  }
  if (key.action != ui::Action::Enter) return false;
  const Item& i = items_[selected_];
  if (i.kind == Item::Does) {
    act(i.id, app);
    return true;
  }
  const bool named = i.kind == Item::OfLoop ? info(static_cast<LoopParam>(i.id)).names != nullptr
                                            : info(static_cast<SongParam>(i.id)).names != nullptr;
  if (named) change(1, false, true);
  return named;
}

void SettingsPage::draw(Canvas& canvas, const ui::Rect& body, ui::App& app) {
  const int head = headRoom();
  if (head) drawHead(canvas, {body.x, body.y, body.w, head}, app);
  ui::ListRow rows[kMaxItems];
  build(rows);
  ui::drawList(canvas, {body.x + 2, body.y + head + 1, body.w - 4, body.h - head - 1}, rows, count_,
               selected_, scroll_);
}

// ---- Loop ----

namespace {

enum LoopAct { kResetLoop };
constexpr Item kLoopItems[] = {
    item(LoopParam::Level),     item(LoopParam::Kit),       item(LoopParam::Releases),
    item(LoopParam::Pitch),     item(LoopParam::Filter),    item(LoopParam::Cutoff),
    item(LoopParam::Resonance), item(LoopParam::Ring),      item(LoopParam::RingNote),
    item(LoopParam::RingDecay), item(LoopParam::Drive),     item(LoopParam::Grit),
    item(LoopParam::Echo),      item(LoopParam::Reverb),    item(LoopParam::Chance),
    item(LoopParam::Direction), item(LoopParam::Speed),     item(LoopParam::Length),
    item(LoopParam::Mute),      item(LoopParam::Solo),      item("reset these settings", kResetLoop),
};
static_assert(sizeof(kLoopItems) / sizeof(kLoopItems[0]) == kLoopParams + 1, "every loop setting");

}  // namespace

LoopPage::LoopPage(Desk& desk) : SettingsPage(desk, kLoopItems, kLoopParams + 1) {}

const char* LoopPage::title() const {
  std::snprintf(title_, sizeof(title_), "loop %d", (desk_.looper.selected() & 7) + 1);
  return title_;
}

bool LoopPage::onKey(const ui::KeyAction& key, ui::App& app) {
  return SettingsPage::onKey(key, app) || sharedKey(desk_, key, app);
}

void LoopPage::drawHead(Canvas& canvas, const ui::Rect& r, ui::App&) {
  static constexpr const char* kStates[] = {"empty", "armed", "recording", "playing", "overdubbing"};
  const int loop = desk_.looper.selected();
  const LoopState state = desk_.looper.state(loop);
  const bool filled = state == LoopState::Playing || state == LoopState::Overdub;
  const char* word = kStates[static_cast<int>(state)];
  if (state == LoopState::Playing && !desk_.looper.playing()) word = "stopped";
  if (state == LoopState::Playing && !desk_.params.audible(loop)) {
    word = desk_.params.get(loop, LoopParam::Mute) ? "muted" : "not soloed";
  }
  int x = r.x + 8;
  x += canvas.text(x, r.y + 3, word, ui::kTextDim) + 8;
  if (filled) {
    // Beats, to a hundredth when it isn't a whole number of them.
    char text[24];
    const int hundredths = (desk_.looper.length(loop) * 100 + kTicksPerBeat / 2) / kTicksPerBeat;
    if (hundredths % 100 == 0) {
      std::snprintf(text, sizeof(text), hundredths == 100 ? "%d beat" : "%d beats", hundredths / 100);
    } else {
      std::snprintf(text, sizeof(text), "%d.%02d beats", hundredths / 100, hundredths % 100);
    }
    const int w = Canvas::textWidth(text, Font::Small);
    const int right = r.right() - 8 - w;
    canvas.text(right, r.y + 3, text, ui::kTextDim);
    ui::drawBar(canvas, {x, r.y + 5, right - 8 - x, 3}, desk_.looper.phase(loop), ui::kTextDim, ui::kPanel);
  }
  canvas.hline(r.x + ui::kMargin, r.bottom() - 1, r.w - 2 * ui::kMargin, ui::kLine);
}

void LoopPage::describe(int, ui::ListRow&) {}

void LoopPage::act(int id, ui::App& app) {
  if (id == kResetLoop) app.confirm("Reset this loop's settings?", this, kResetLoop);
}

void LoopPage::onConfirm(int id, ui::App&) {
  if (id != kResetLoop) return;
  const int loop = desk_.looper.selected();
  // The settings, not whether it's heard.
  const int mute = desk_.params.get(loop, LoopParam::Mute);
  const int solo = desk_.params.get(loop, LoopParam::Solo);
  desk_.params.resetLoop(loop);
  desk_.params.set(loop, LoopParam::Mute, mute);
  desk_.params.set(loop, LoopParam::Solo, solo);
}

// ---- Mixer ----

bool MixerPage::onKey(const ui::KeyAction& key, ui::App& app) {
  const int loop = desk_.looper.selected();
  if (key.action == ui::Action::Up || key.action == ui::Action::Down) {
    selected_ = clampInt(selected_ + (key.action == ui::Action::Up ? -1 : 1), 0, kRowCount - 1);
    return true;
  }
  if (key.action == ui::Action::Enter) {
    app.setPage(kLoopPage);
    return true;
  }
  const int side = sideOf(key);
  if (side == 0) return sharedKey(desk_, key, app);
  if (selected_ == kFaders && (key.action == ui::Action::Left || key.action == ui::Action::Right)) {
    send(desk_, Command::Select, (loop + side + kLoops) % kLoops);
    return true;
  }
  const ParamInfo& i = info(LoopParam::Level);  // they all go from 0 to 100
  const int by = side * (key.big ? i.big : i.step);
  if (selected_ == kMaster) {
    desk_.params.set(SongParam::Level, desk_.params.get(SongParam::Level) + by);
  } else {
    const LoopParam p = selected_ == kFaders ? LoopParam::Level
                                             : (selected_ == kEcho ? LoopParam::Echo : LoopParam::Reverb);
    desk_.params.set(loop, p, desk_.params.get(loop, p) + by);
  }
  return true;
}

void MixerPage::draw(Canvas& canvas, const ui::Rect& body, ui::App&) {
  const Params& params = desk_.params;
  const int selected = desk_.looper.selected();
  const int colW = (Canvas::kWidth - 2 * ui::kMargin) / kLoops;
  const int top = body.y + 3;
  constexpr int kFaderH = 58;
  const bool focus = selected_ == kFaders;
  for (int l = 0; l < kLoops; ++l) {
    const int x = ui::kMargin + l * colW;
    const bool audible = params.audible(l);
    const bool solo = params.get(l, LoopParam::Solo) != 0;
    const bool mute = params.get(l, LoopParam::Mute) != 0;
    if (l == selected) canvas.fillRect(x, top - 2, colW - 2, kFaderH + 15, focus ? ui::kPanelHi : ui::kPanel);
    const int level = kFaderH * params.get(l, LoopParam::Level) / 100;
    canvas.fillRect(x + 7, top, 5, kFaderH, ui::kLine);
    canvas.fillRect(x + 7, top + kFaderH - level, 5, level, audible ? ui::kText : ui::kTextDim);
    // The meter beside it.
    shown_[l] = std::fmax(desk_.board.takePeak(l), shown_[l] * 0.8f);
    const int peak = clampInt(static_cast<int>(std::sqrt(shown_[l]) * static_cast<float>(kFaderH)), 0, kFaderH);
    canvas.fillRect(x + 15, top + kFaderH - peak, 3, peak, ui::kTextDim);

    const char number[2] = {static_cast<char>('1' + l), '\0'};
    const ui::Rect label{x + 2, top + kFaderH + 2, colW - 6, 10};
    if (solo) canvas.fillRect(label, ui::kAccent);
    canvas.text(label, mute ? "mute" : number, solo ? ui::kBlack : (audible ? ui::kText : ui::kTextDim),
                Font::Small, Align::Center);
  }
  ui::ListRow rows[kRowCount - 1];
  const auto fill = [&](int row, const char* label, int v) {
    ui::ListRow& r = rows[row - 1];
    r.label = label;
    std::snprintf(r.value, sizeof(r.value), "%d%%", v);
    r.bar = static_cast<float>(v) / 100.0f;
  };
  fill(kEcho, "to the echo", params.get(selected, LoopParam::Echo));
  fill(kReverb, "to the reverb", params.get(selected, LoopParam::Reverb));
  fill(kMaster, "master volume", params.get(SongParam::Level));
  const int listTop = top + kFaderH + 15;
  ui::drawList(canvas, {body.x + 2, listTop, body.w - 4, body.bottom() - listTop}, rows, kRowCount - 1,
               focus ? -1 : selected_ - 1, scroll_);
}

// ---- Master ----

namespace {

constexpr Item kMasterItems[] = {
    item(SongParam::Level),       item(SongParam::Sweep),       item(SongParam::Drive),
    item(SongParam::Grit),        item(SongParam::EchoTime),    item(SongParam::EchoRepeats),
    item(SongParam::EchoTone),    item(SongParam::EchoLevel),   item(SongParam::ReverbSize),
    item(SongParam::ReverbDecay), item(SongParam::ReverbLevel), item(SongParam::PunchSize),
    item(SongParam::TiltTo),      item(SongParam::TiltDepth),   item(SongParam::ShakeTo),
};

enum SongAct { kSongs, kSave, kNew };
constexpr Item kSongItems[] = {
    item("song", kSongs),
    item("save", kSave),
    item("new song", kNew),
    item(SongParam::Tempo),
    item(SongParam::TempoFrom),
    item(SongParam::BeatsPerBar),
    item(SongParam::Bars),
    item(SongParam::Metronome),
    item(SongParam::Quantize),
    item(SongParam::Grid),
    item(SongParam::Humanize),
    item(SongParam::RollFeel),
    item(SongParam::Pitched),
    item(SongParam::Scale),
    item(SongParam::ClockOut),
    item(SongParam::NotesOut),
    item(SongParam::NotesIn),
    item(SongParam::NotesInChannel),
};
constexpr int kMasterCount = static_cast<int>(sizeof(kMasterItems) / sizeof(kMasterItems[0]));
constexpr int kSongCount = static_cast<int>(sizeof(kSongItems) / sizeof(kSongItems[0]));
static_assert(kMasterCount + kSongCount - 3 == kSongParams, "every song setting is on one of the two");

}  // namespace

MasterPage::MasterPage(Desk& desk) : SettingsPage(desk, kMasterItems, kMasterCount) {}

bool MasterPage::onKey(const ui::KeyAction& key, ui::App& app) {
  return SettingsPage::onKey(key, app) || sharedKey(desk_, key, app);
}

bool MasterPage::matters(const Item& i) const {
  if (i.kind == Item::OfSong && static_cast<SongParam>(i.id) == SongParam::TiltDepth) {
    return desk_.params.get(SongParam::TiltTo) != 0;
  }
  return SettingsPage::matters(i);
}

// ---- Songs ----

bool SongsPage::onKey(const ui::KeyAction& key, ui::App& app) {
  Songs& songs = desk_.songs;
  if (key.action == ui::Action::Up || key.action == ui::Action::Down) {
    selected_ = clampInt(selected_ + (key.action == ui::Action::Up ? -1 : 1), 0, Songs::kSlots - 1);
    return true;
  }
  if (isDelete(key)) {
    if (songs.used(selected_)) app.confirm("Delete this song?", this, kErase);
    return true;
  }
  if (key.action == ui::Action::Enter) {
    if (!songs.used(selected_)) {
      save(selected_, app);
    } else if (songs.changed()) {
      app.confirm("Lose the changes you've made?", this, kLose);
    } else {
      open(app);
    }
    return true;
  }
  if (key.action != ui::Action::Char || !key.pressed) return false;
  if (key.ch == 's') {
    save(selected_, app);
    return true;
  }
  if (key.ch == 'n') {
    // Renaming saves the song in hand under the new name, so it has to be this one.
    if (!songs.used(selected_)) return true;
    if (songs.current() != selected_) {
      app.toast("open it first");
    } else {
      askName(app);
    }
    return true;
  }
  if (key.ch == ' ') {
    send(desk_, Command::PlayStop);
    return true;
  }
  return false;
}

void SongsPage::askName(ui::App& app) {
  app.editText("Name", desk_.songs.name(selected_), this, kName, Songs::kNameLength);
}

void SongsPage::save(int slot, ui::App& app) {
  selected_ = slot;
  if (!desk_.songs.used(slot)) {
    askName(app);
    return;
  }
  std::snprintf(pending_, sizeof(pending_), "%s", desk_.songs.name(slot));
  if (desk_.songs.current() != slot) {
    app.confirm("Replace the song here?", this, kReplace);
  } else {
    finishSave(app);
  }
}

void SongsPage::finishSave(ui::App& app) {
  if (desk_.songs.playing()) {
    app.confirm("Stop the music and save?", this, kStopAndSave);
    return;
  }
  app.toast(desk_.songs.save(selected_, pending_) ? "saved" : desk_.songs.error());
}

void SongsPage::open(ui::App& app) {
  if (!desk_.songs.open(selected_)) {
    app.toast(desk_.songs.error());
    return;
  }
  char text[40];
  std::snprintf(text, sizeof(text), "opened %s", desk_.songs.name(selected_));
  app.toast(text);
  app.setPage(kLoopsPage);
}

void SongsPage::onConfirm(int id, ui::App& app) {
  switch (id) {
    case kReplace:
      finishSave(app);
      break;
    case kStopAndSave:
      app.toast(desk_.songs.save(selected_, pending_) ? "saved" : desk_.songs.error());
      break;
    case kLose:
      open(app);
      break;
    case kErase:
      app.toast(desk_.songs.erase(selected_) ? "deleted" : desk_.songs.error());
      break;
    default:
      break;
  }
}

void SongsPage::onText(int id, const char* text, ui::App& app) {
  if (id != kName) return;
  if (!text[0]) {
    app.toast("it needs a name");
    return;
  }
  std::snprintf(pending_, sizeof(pending_), "%s", text);
  finishSave(app);
}

void SongsPage::draw(Canvas& canvas, const ui::Rect& body, ui::App&) {
  const Songs& songs = desk_.songs;
  ui::ListRow rows[Songs::kSlots];
  char labels[Songs::kSlots][Songs::kNameLength + 5];
  for (int i = 0; i < Songs::kSlots; ++i) {
    std::snprintf(labels[i], sizeof(labels[i]), "%2d  %s", i + 1, songs.name(i));
    rows[i].label = labels[i];
    if (i == songs.current()) {
      std::snprintf(rows[i].value, sizeof(rows[i].value), songs.changed() ? "open, changed" : "open");
    } else if (!songs.used(i)) {
      std::snprintf(rows[i].value, sizeof(rows[i].value), "empty");
      rows[i].valueColor = ui::kTextDim;
    }
  }
  constexpr int kFoot = 11;
  ui::drawList(canvas, {body.x + 2, body.y + 1, body.w - 4, body.h - 1 - kFoot}, rows, Songs::kSlots,
               selected_, scroll_);
  canvas.text({0, body.bottom() - kFoot, Canvas::kWidth, kFoot},
              songs.used(selected_) ? "enter open  s save  n name  del delete" : "enter saves the song here",
              ui::kTextDim, Font::Small, Align::Center);
}

// ---- Song ----

SongPage::SongPage(Desk& desk) : SettingsPage(desk, kSongItems, kSongCount), songs_(desk) {
  selected_ = 3;  // the tempo
}

bool SongPage::onKey(const ui::KeyAction& key, ui::App& app) {
  if (SettingsPage::onKey(key, app)) return true;
  if (key.action == ui::Action::Char && key.pressed && key.ch == ' ') {
    send(desk_, Command::PlayStop);
    return true;
  }
  return sharedKey(desk_, key, app);
}

bool SongPage::matters(const Item& i) const {
  if (i.kind != Item::OfSong) return true;
  const TempoFrom from = static_cast<TempoFrom>(desk_.params.get(SongParam::TempoFrom));
  switch (static_cast<SongParam>(i.id)) {
    case SongParam::Tempo: return desk_.looper.hasTempo() && from != TempoFrom::Midi;
    case SongParam::Bars: return from != TempoFrom::FirstLoop;
    case SongParam::Scale: return desk_.params.get(SongParam::Pitched) != 0;
    case SongParam::ClockOut: return from != TempoFrom::Midi;
    case SongParam::NotesInChannel: return desk_.params.get(SongParam::NotesIn) != 0;
    default: return true;
  }
}

void SongPage::describe(int id, ui::ListRow& row) {
  const Songs& songs = desk_.songs;
  if (id == kSongs) {
    const int slot = songs.current();
    std::snprintf(row.value, sizeof(row.value), "%s%s", slot < 0 ? "not saved" : songs.name(slot),
                  slot >= 0 && songs.changed() ? " *" : "");
    if (slot < 0) row.valueColor = ui::kTextDim;
  }
}

void SongPage::act(int id, ui::App& app) {
  Songs& songs = desk_.songs;
  switch (id) {
    case kSongs:
      songs_.select(songs.current());
      app.push(&songs_);
      break;
    case kSave:
      if (songs.current() >= 0) {
        songs_.save(songs.current(), app);
      } else {
        // The first empty place, to look at before saving into it.
        int slot = 0;
        while (slot < Songs::kSlots - 1 && songs.used(slot)) ++slot;
        songs_.select(slot);
        app.push(&songs_);
      }
      break;
    case kNew:
      app.confirm("Start a new song?", this, kNew);
      break;
    default:
      break;
  }
}

void SongPage::onConfirm(int id, ui::App& app) {
  if (id != kNew) return;
  desk_.songs.newSong();
  app.toast("new song");
  app.setPage(kLoopsPage);
}

// ---- All of them ----

void Pages::addTo(ui::App& app) {
  app.addPage(&loops);
  app.addPage(&loop);
  app.addPage(&mixer);
  app.addPage(&master);
  app.addPage(&song);
  app.addPage(&system);
}

Focus Pages::focus(ui::App& app) {
  if (app.splashShowing()) return Focus::None;
  const ui::Screen* top = app.top();
  if (top == &loops) return Focus::Loops;
  if (top == &loop || top == &mixer || top == &master) return Focus::Pads;
  return Focus::None;
}

}  // namespace clack
