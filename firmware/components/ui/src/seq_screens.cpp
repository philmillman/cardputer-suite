#include "ui/seq_screens.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "synth/patch.h"
#include "ui/app.h"
#include "ui/guitar_synth.h"
#include "ui/profiles.h"
#include "ui/theme.h"

namespace ui {
namespace {

constexpr char kPianoKeys[] = "awsedftgyhujkolp;";
constexpr int kWindow = 16;  // steps shown at once

int directionOf(const KeyAction& key) {
  switch (key.action) {
    case Action::Inc:
    case Action::Right: return 1;
    case Action::Dec:
    case Action::Left: return -1;
    default: return 0;
  }
}

void formatBpm(uint32_t hundredths, char* out, size_t size) {
  std::snprintf(out, size, "%lu.%lu BPM", static_cast<unsigned long>(hundredths / 100),
                static_cast<unsigned long>(hundredths % 100 / 10));
}

int wrap(int value, int count) { return ((value % count) + count) % count; }

// The transport and pattern, along the top of the Patterns and Steps pages.
void drawTransport(Canvas& canvas, const Rect& body, SeqMode& seq) {
  char text[24];
  const seq::Sequencer& s = seq.sequencer();
  const bool playing = s.playing();
  const Rect badge{kMargin, body.y + 2, 34, 11};
  canvas.fillRect(badge, playing ? kGood : kPanelHi);
  canvas.text(badge, playing ? "PLAY" : "STOP", playing ? kBlack : kTextDim, Font::Small,
              Align::Center);
  int x = badge.right() + 4;
  if (seq.recording()) {
    const Rect rec{x, body.y + 2, 22, 11};
    canvas.fillRect(rec, kBad);
    canvas.text(rec, "REC", kBlack, Font::Small, Align::Center);
    x = rec.right() + 4;
  }
  std::snprintf(text, sizeof(text), "P%02d", seq.pattern() + 1);
  x += canvas.text(x + 2, body.y + 4, text, kWhite) + 2;
  if (s.queuedPattern() >= 0) {
    std::snprintf(text, sizeof(text), ">%02d", s.queuedPattern() + 1);
    canvas.text(x + 2, body.y + 4, text, kWarn);
  }
  if (seq.project().externalClock) {
    std::snprintf(text, sizeof(text), "EXT CLOCK");
  } else {
    formatBpm(seq.project().bpmHundredths, text, sizeof(text));
  }
  // The swing, if there is any, left of the tempo.
  const int w = canvas.text({kMargin, body.y + 2, Canvas::kWidth - 2 * kMargin, 11}, text, kText,
                            Font::Small, Align::Right);
  if (seq.project().swing > seq::kMinSwing) {
    std::snprintf(text, sizeof(text), "sw%d", seq.project().swing);
    canvas.text({kMargin, body.y + 2, Canvas::kWidth - 2 * kMargin - w - 5, 11}, text, kInfo,
                Font::Small, Align::Right);
  }
}

}  // namespace

// ---- Copying patterns ----

void copyPatternTo(SeqMode& seq, int to, App& app, Screen* owner, int confirmId) {
  if (to == seq.pattern()) return;
  if (seq.patternEmpty(to)) {
    finishCopyPatternTo(seq, to, app);
    return;
  }
  char text[40];
  std::snprintf(text, sizeof(text), "Copy over pattern %02d?", to + 1);
  app.confirm(text, owner, confirmId);
}

void finishCopyPatternTo(SeqMode& seq, int to, App& app) {
  char text[32];
  if (seq.copyPatternTo(to)) {
    std::snprintf(text, sizeof(text), "Copied to pattern %02d", to + 1);
  } else {
    std::snprintf(text, sizeof(text), "No room for its steps");
  }
  app.toast(text);
}

// ---- Patterns ----

void PatternsScreen::onConfirm(int id, App& app) {
  if (id == kConfirmCopy) finishCopyPatternTo(seq_, wrap(seq_.pattern() + 1, seq::kPatterns), app);
}

bool PatternsScreen::onKey(const KeyAction& key, App& app) {
  SeqMode::Lock lock(seq_);
  seq::Project& p = seq_.project();
  switch (key.action) {
    case Action::Up:
      seq_.setTrack(wrap(seq_.track() - 1, seq::kTracks));
      return true;
    case Action::Down:
      seq_.setTrack(wrap(seq_.track() + 1, seq::kTracks));
      return true;
    case Action::Left:
      seq_.queuePattern(seq_.pattern() - 1);
      return true;
    case Action::Right:
      seq_.queuePattern(seq_.pattern() + 1);
      return true;
    case Action::Inc:
    case Action::Dec:
      seq_.setBpm(static_cast<int>(p.bpmHundredths) +
                  (key.action == Action::Inc ? 1 : -1) * (key.big ? 1000 : 100));
      return true;
    case Action::Enter:
      app.setPage(1);  // Steps
      return true;
    case Action::Char:
      if (!key.pressed) return false;
      if (key.ch == ' ') {
        seq_.togglePlay();
      } else if (key.ch == 'm') {
        seq_.toggleMute(seq_.track());
      } else if (key.ch == 's') {
        seq_.toggleSolo(seq_.track());
      } else if (key.ch == 'c') {
        copyPatternTo(seq_, wrap(seq_.pattern() + 1, seq::kPatterns), app, this, kConfirmCopy);
      } else if (key.ch == 't') {
        seq_.tap();
      } else if (key.ch == 'r') {
        seq_.setRecording(!seq_.recording());
      } else if (key.ch >= '1' && key.ch <= '8') {
        seq_.setTrack(key.ch - '1');
      } else {
        return false;
      }
      return true;
    default:
      return false;
  }
}

void PatternsScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  const seq::Project& p = seq_.project();
  const seq::Sequencer& s = seq_.sequencer();
  drawTransport(canvas, body, seq_);

  char text[12];
  const int top = body.y + 16;
  const int rowH = 13;
  const int stripX = 46;
  const int cellW = (Canvas::kWidth - kMargin - stripX) / kWindow;
  const uint8_t pattern = static_cast<uint8_t>(seq_.pattern());
  for (int t = 0; t < seq::kTracks; ++t) {
    const seq::Track& track = p.tracks[t];
    const bool silent = p.silenced(t);
    const int y = top + t * rowH;
    const bool selected = t == seq_.track();
    if (selected) {
      canvas.fillRect(0, y - 1, Canvas::kWidth, rowH, kPanel);
      canvas.fillRect(0, y - 1, 2, rowH, kAccent);
    }
    std::snprintf(text, sizeof(text), "%d", t + 1);
    canvas.text(kMargin + 2, y + 2, text, selected ? kAccent : kTextDim);
    std::snprintf(text, sizeof(text), "%s%d", profiles().internal(track.profile) ? "S" : "c",
                  track.channel + 1);
    canvas.text(kMargin + 12, y + 2, text, silent ? kLine : kTextDim);
    if (track.solo) {
      canvas.text(stripX - 9, y + 2, "S", kInfo);
    } else if (track.muted) {
      canvas.text(stripX - 9, y + 2, "M", kWarn);
    }

    const int length = p.lengths[pattern][t];
    const int position = s.playing() ? s.stepPosition(static_cast<uint8_t>(t)) : -1;
    // Long tracks show the 16 steps around the playhead.
    const int first = position >= 0 ? (position / kWindow) * kWindow : 0;
    const uint8_t filled = profiles().internal(track.profile) ? kAccent : kInfo;  // as on Steps
    for (int i = 0; i < kWindow && first + i < length; ++i) {
      const int index = first + i;
      const Rect cell{stripX + i * cellW, y + 1, cellW - 1, rowH - 3};
      const bool hasNotes = p.steps.find(pattern, static_cast<uint8_t>(t),
                                         static_cast<uint8_t>(index)) != nullptr;
      uint8_t color = (index % 4 == 0) ? kLine : kPanelHi;
      if (hasNotes) color = silent ? kTextDim : filled;
      canvas.fillRect(cell, color);
      if (index == position) canvas.rect(cell, kWhite);
    }
  }
}

// ---- Steps ----

StepsScreen::StepsScreen(SeqMode& seq) : seq_(seq) {
  for (int16_t& note : held_) note = -1;
}

void StepsScreen::releaseAll() {
  for (int16_t& note : held_) {
    if (note >= 0) seq_.liveInput(midi::Event::noteOff(0, static_cast<uint8_t>(note)));
    note = -1;
  }
}

void StepsScreen::onHide(App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  releaseAll();
}

void StepsScreen::moveCursor(int delta) {
  cursor_ = wrap(cursor_ + delta, std::max(1, seq_.length()));
}

bool StepsScreen::onPianoKey(const KeyAction& key) {
  if (key.action == Action::Inc || key.action == Action::Dec) {
    if (key.pressed) octave_ = std::clamp(octave_ + (key.action == Action::Inc ? 1 : -1), 1, 7);
    return true;
  }
  if (key.action != Action::Char || key.fn) return false;
  const char* at = std::strchr(kPianoKeys, key.ch);
  if (!at || key.ch == '\0') return false;
  const int index = static_cast<int>(at - kPianoKeys);
  if (key.pressed) {
    if (held_[index] >= 0) return true;
    const int note = (octave_ + 1) * 12 + index;
    if (note > 127) return true;
    held_[index] = static_cast<int16_t>(note);
    // Stopped, the keys build the chord on the cursor's step. Playing, they play along,
    // or record when recording is on.
    if (!seq_.playing()) seq_.toggleNote(cursor_, static_cast<uint8_t>(note));
    seq_.liveInput(midi::Event::noteOn(0, static_cast<uint8_t>(note), 100));
  } else if (held_[index] >= 0) {
    seq_.liveInput(midi::Event::noteOff(0, static_cast<uint8_t>(held_[index])));
    held_[index] = -1;
  }
  return true;
}

bool StepsScreen::onKey(const KeyAction& key, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  cursor_ = std::min(cursor_, std::max(0, seq_.length() - 1));
  if (keyEntry_ && onPianoKey(key)) return true;
  if (!key.pressed) return false;

  switch (key.action) {
    case Action::Left: moveCursor(-1); return true;
    case Action::Right: moveCursor(1); return true;
    case Action::Up: moveCursor(-8); return true;
    case Action::Down: moveCursor(8); return true;
    case Action::Enter:
      if (keyEntry_) {
        moveCursor(1);
      } else {
        seq_.toggleStep(cursor_);
      }
      return true;
    case Action::Back:
      if (key.ch == kKeyDelete) {
        seq_.clearStep(cursor_);
        return true;
      }
      if (keyEntry_) {
        releaseAll();
        keyEntry_ = false;
        return true;
      }
      return false;
    case Action::Inc:
    case Action::Dec: {
      const int direction = key.action == Action::Inc ? 1 : -1;
      int step = 1;
      if (key.big) step = param_ == StepParam::Note ? 12 : (param_ == StepParam::Velocity ? 10 : 5);
      seq_.changeStep(cursor_, param_, direction * step);
      return true;
    }
    case Action::Char:
      switch (key.ch) {
        case ' ': seq_.togglePlay(); return true;
        case 'r': seq_.setRecording(!seq_.recording()); return true;
        case 'e': keyEntry_ = true; return true;
        case 'n': param_ = StepParam::Note; return true;
        case 'v': param_ = StepParam::Velocity; return true;
        case 'g': param_ = StepParam::Gate; return true;
        case 'p': param_ = StepParam::Probability; return true;
        case 'x': param_ = StepParam::Ratchet; return true;
        default: return false;
      }
    default:
      return false;
  }
}

void StepsScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  const seq::Project& p = seq_.project();
  const seq::Sequencer& s = seq_.sequencer();
  const int length = std::max(1, seq_.length());
  cursor_ = std::min(cursor_, length - 1);
  const seq::Track& track = p.tracks[seq_.track()];
  char text[48];

  // Which track, and where.
  std::snprintf(text, sizeof(text), "T%d %s ch%d", seq_.track() + 1, outputName(track.profile),
                track.channel + 1);
  canvas.text(kMargin, body.y + 3, text, kText);
  const int page = cursor_ / kWindow;
  const int pages = (length + kWindow - 1) / kWindow;
  std::snprintf(text, sizeof(text), "%d/%d", page + 1, pages);
  int right = Canvas::kWidth - kMargin;
  right -= canvas.text({right - 30, body.y + 3, 30, 8}, text, kTextDim, Font::Small, Align::Right);
  if (seq_.recording()) {
    const Rect rec{right - 30, body.y + 1, 22, 11};
    canvas.fillRect(rec, kBad);
    canvas.text(rec, "REC", kBlack, Font::Small, Align::Center);
    right = rec.x;
  }
  if (keyEntry_) {
    const Rect keys{right - 32, body.y + 1, 28, 11};
    canvas.fillRect(keys, kAccent);
    canvas.text(keys, "KEYS", kBlack, Font::Small, Align::Center);
    right = keys.x;
  }
  if (s.playing()) {
    const int w = Canvas::textWidth("PLAY", Font::Small);
    canvas.text(right - w - 6, body.y + 3, "PLAY", kGood);
  }

  // The grid: two rows of eight.
  const int position = s.playing() ? s.stepPosition(static_cast<uint8_t>(seq_.track())) : -1;
  const int cellW = (Canvas::kWidth - 2 * kMargin) / 8;
  const int cellH = 32;
  const int gridTop = body.y + 15;
  const bool synthTrack = profiles().internal(track.profile);
  const uint8_t filled = synthTrack ? kAccentDim : kInfoDim;
  for (int i = 0; i < kWindow; ++i) {
    const int index = page * kWindow + i;
    const Rect cell{kMargin + (i % 8) * cellW, gridTop + (i / 8) * (cellH + 2), cellW - 2, cellH};
    if (index >= length) {
      canvas.fillRect(cell, kBg);
      continue;
    }
    const seq::Step* st = seq_.step(index);
    canvas.fillRect(cell, st ? filled : (index % 4 == 0 ? kPanelHi : kPanel));
    std::snprintf(text, sizeof(text), "%d", index + 1);
    canvas.text(cell.x + 2, cell.y + 2, text, st ? kText : kLine);
    if (st) {
      noteName(st->notes[0], text, sizeof(text));
      canvas.text(cell.x + 2, cell.y + 12, text, st->probability < 100 ? kTextDim : kWhite,
                  Font::Small, cell.w - 3);
      if (st->count > 1) {
        std::snprintf(text, sizeof(text), "+%d", st->count - 1);
        canvas.text(cell.x + 2, cell.y + 22, text, kTextDim);
      }
      if (st->ratchet > 1) {
        std::snprintf(text, sizeof(text), "x%d", st->ratchet);
        canvas.text({cell.x, cell.y + 22, cell.w - 2, 8}, text, kInfo, Font::Small, Align::Right);
      }
      // Velocity as a bar up the right edge.
      const int barH = (cell.h - 4) * st->velocity / 127;
      canvas.fillRect(cell.right() - 3, cell.bottom() - 2 - barH, 2, barH,
                      synthTrack ? kAccent : kInfo);
    }
    if (index == position) canvas.fillRect(cell.x, cell.bottom() - 3, cell.w, 3, kWhite);
    if (index == cursor_) {
      canvas.rect(cell, kAccent);
      canvas.rect(cell.inset(1), kAccent);
    }
  }

  // The cursor's step.
  const int footer = gridTop + 2 * (cellH + 2) + 2;
  const seq::Step* st = seq_.step(cursor_);
  if (st) {
    int x = kMargin;
    for (int i = 0; i < st->count; ++i) {
      noteName(st->notes[i], text, sizeof(text));
      x += canvas.text(x, footer, text, kWhite) + 6;
    }
  } else {
    noteName(seq_.entryNote(), text, sizeof(text));
    char line[40];
    std::snprintf(line, sizeof(line), "Empty. Enter adds %s", text);
    canvas.text(kMargin, footer, line, kTextDim);
  }

  struct Field {
    StepParam param;
    char text[12];
  } fields[5] = {{StepParam::Note, "Note"},
                 {StepParam::Velocity, ""},
                 {StepParam::Gate, ""},
                 {StepParam::Probability, ""},
                 {StepParam::Ratchet, ""}};
  if (st) {
    std::snprintf(fields[1].text, sizeof(fields[1].text), "Vel %d", st->velocity);
    std::snprintf(fields[2].text, sizeof(fields[2].text), "Gate %d%%", st->gate);
    std::snprintf(fields[3].text, sizeof(fields[3].text), "Prob %d%%", st->probability);
    std::snprintf(fields[4].text, sizeof(fields[4].text), "x%d", st->ratchet);
  } else {
    std::snprintf(fields[1].text, sizeof(fields[1].text), "Vel -");
    std::snprintf(fields[2].text, sizeof(fields[2].text), "Gate -");
    std::snprintf(fields[3].text, sizeof(fields[3].text), "Prob -");
    std::snprintf(fields[4].text, sizeof(fields[4].text), "x-");
  }
  int x = kMargin;
  for (const Field& f : fields) {
    const bool active = f.param == param_;
    const int w = canvas.text(x, footer + 11, f.text, active ? kAccent : (st ? kText : kLine));
    if (active) canvas.hline(x, footer + 19, w, kAccent);
    x += w + 8;
  }
  if (keyEntry_) {
    std::snprintf(text, sizeof(text), "Keys play, octave %d   ` done", octave_);
    canvas.text(kMargin, footer + 23, text, kTextDim);
  }
}

// ---- Track ----

void TrackScreen::build(ListRow* rows) {
  static const char* const kArps[] = {"Off", "Up", "Down", "Up-down", "Random", "As played"};
  static const char* const kChords[] = {"Off",   "Octave", "Fifth", "Power",   "Major",
                                        "Minor", "Sus2",   "Sus4",  "Major 7", "Minor 7"};
  static const char* const kScales[] = {"Chromatic", "Major",      "Minor",      "Dorian",
                                        "Phrygian",  "Lydian",     "Mixolydian", "Harm minor",
                                        "Maj penta", "Min penta"};
  static const char* const kRoots[] = {"C", "C#", "D", "D#", "E", "F",
                                       "F#", "G", "G#", "A", "A#", "B"};
  static const char* const kCurves[] = {"As played", "Fixed", "Scale", "Compress"};
  static const char* const kLabels[kRows] = {
      "Track",       "Output",      "Channel",       "  Sound",     "  Voices",
      "  Level",     "Length",      "Step size",
      "Mute",        "Solo",        "Arp",         "  Arp rate",    "  Arp octaves", "  Arp gate",
      "Transpose",   "Chord",       "Scale",         "  Root",      "Echo repeats",
      "  Echo time", "  Echo decay", "Humanize time", "Humanize vel", "Velocity",
      "  Amount",    "Modulators"};

  const seq::Project& p = seq_.project();
  const seq::Track& t = p.tracks[seq_.track()];
  const seq::FxConfig& fx = t.fx;
  for (int i = 0; i < kRows; ++i) {
    rows[i] = ListRow{};
    rows[i].label = kLabels[i];
  }
  auto value = [&](int row, const char* format, int v) {
    std::snprintf(rows[row].value, sizeof(rows[row].value), format, v);
  };
  auto text = [&](int row, const char* v) {
    std::snprintf(rows[row].value, sizeof(rows[row].value), "%s", v);
  };
  value(kTrack, "%d", seq_.track() + 1);
  rows[kTrack].valueColor = kAccent;
  text(kOutput, outputName(t.profile));
  value(kChannel, "%d", t.channel + 1);
  // The synth's sound, which only means something when the track plays the synth.
  const int soundTrack = seq_.synthSoundTrack(seq_.track());
  if (soundTrack >= 0 && soundTrack != seq_.track()) {
    // Another synth track on the same channel sets the sound.
    std::snprintf(rows[kSound].value, sizeof(rows[kSound].value), "T%d's", soundTrack + 1);
    rows[kSound].valueColor = kWarn;
    rows[kVoices].valueColor = kTextDim;
    rows[kLevel].valueColor = kTextDim;
  } else {
    text(kSound, seq_.trackSoundName(seq_.track()));
    if (soundTrack < 0) {
      for (int r : {kSound, kVoices, kLevel}) rows[r].valueColor = kTextDim;
    }
  }
  value(kVoices, "%d", t.synthVoices);
  value(kLevel, "%d%%", t.synthLevel);
  value(kLength, "%d steps", p.lengths[seq_.pattern()][seq_.track()]);
  formatDivision(t.stepTicks, rows[kStepSize].value, sizeof(rows[kStepSize].value));
  text(kMute, t.muted ? "Muted" : "Off");
  rows[kMute].valueColor = t.muted ? kWarn : kText;
  text(kSolo, t.solo ? "Soloed" : "Off");
  rows[kSolo].valueColor = t.solo ? kInfo : kText;
  text(kArp, kArps[static_cast<int>(t.arp.mode)]);
  formatDivision(t.arp.rateTicks, rows[kArpRate].value, sizeof(rows[kArpRate].value));
  value(kArpOctaves, "%d", t.arp.octaves);
  value(kArpGate, "%d%%", t.arp.gate);
  value(kTranspose, fx.transpose == 0 ? "0" : "%+d", fx.transpose);
  text(kChord, kChords[static_cast<int>(fx.chord)]);
  text(kScale, kScales[static_cast<int>(fx.scale)]);
  text(kRoot, kRoots[fx.scaleRoot % 12]);
  value(kEchoRepeats, fx.echoRepeats == 0 ? "Off" : "%d", fx.echoRepeats);
  formatDivision(fx.echoTicks, rows[kEchoTime].value, sizeof(rows[kEchoTime].value));
  value(kEchoDecay, "%d%%", fx.echoDecay);
  value(kHumanizeTime, fx.humanizeTicks == 0 ? "Off" : "%d ticks", fx.humanizeTicks);
  value(kHumanizeVelocity, fx.humanizeVelocity == 0 ? "Off" : "+/-%d", fx.humanizeVelocity);
  text(kVelocity, kCurves[static_cast<int>(fx.curve)]);
  value(kVelocityAmount, "%d", fx.curveAmount);
  int modsOn = 0;
  for (const seq::CcMod& m : t.mods) modsOn += m.source != seq::ModSource::Off ? 1 : 0;
  if (modsOn) {
    value(kModulators, "%d on", modsOn);
  } else {
    text(kModulators, "Off");
    rows[kModulators].valueColor = kTextDim;
  }
  rows[kModulators].opens = true;

  // Settings that do nothing as things are set are dimmed.
  const bool arpOff = t.arp.mode == seq::ArpMode::Off;
  for (int r : {kArpRate, kArpOctaves, kArpGate}) {
    if (arpOff) rows[r].valueColor = kTextDim;
  }
  if (fx.scale == seq::Scale::Chromatic) rows[kRoot].valueColor = kTextDim;
  if (fx.echoRepeats == 0) {
    rows[kEchoTime].valueColor = kTextDim;
    rows[kEchoDecay].valueColor = kTextDim;
  }
  if (fx.curve == seq::VelocityCurve::Thru) rows[kVelocityAmount].valueColor = kTextDim;
}

void TrackScreen::change(int row, int d, bool big) {
  seq::Project& p = seq_.project();
  seq::Track& t = p.tracks[seq_.track()];
  seq::FxConfig& fx = t.fx;
  auto step = [&](int v, int small, int large, int lo, int hi) {
    return std::clamp(v + d * (big ? large : small), lo, hi);
  };
  auto division = [&](int ticks) {
    return static_cast<uint8_t>(divisionTicks(divisionIndex(ticks) + d));
  };
  switch (row) {
    case kTrack: seq_.setTrack(wrap(seq_.track() + d, seq::kTracks)); return;
    case kOutput: {
      t.profile = static_cast<uint8_t>(wrap(t.profile + d, profiles().count()));
      // A synth profile knows which channel its synth listens on.
      const int channel = profiles().at(t.profile).channel;
      if (channel >= 0) t.channel = static_cast<uint8_t>(channel);
      // A track switched to the internal synth moves to a channel of its own (its track
      // number) if another synth track has its channel, so it gets its own sound.
      if (profiles().internal(t.profile)) {
        auto sharedWith = [&](uint8_t ch) {
          for (int i = 0; i < seq::kTracks; ++i) {
            const seq::Track& other = p.tracks[i];
            if (i != seq_.track() && profiles().internal(other.profile) &&
                other.channel == ch) {
              return true;
            }
          }
          return false;
        };
        const auto own = static_cast<uint8_t>(seq_.track());
        if (sharedWith(t.channel) && !sharedWith(own)) t.channel = own;
      }
      seq_.applySynth();
      break;
    }
    case kChannel:
      t.channel = static_cast<uint8_t>(wrap(t.channel + d, 16));
      seq_.applySynth();
      break;
    case kSound:
      seq_.stepTrackSound(seq_.track(), d);
      break;
    case kVoices:
      t.synthVoices = static_cast<uint8_t>(step(t.synthVoices, 1, 6, 1, seq::kMaxSynthVoices));
      seq_.applySynth();
      break;
    case kLevel:
      t.synthLevel = static_cast<uint8_t>(step(t.synthLevel, 5, 25, 0, 100));
      seq_.applySynth();
      break;
    case kLength: {
      uint8_t& length = p.lengths[seq_.pattern()][seq_.track()];
      length = static_cast<uint8_t>(step(length, 1, 4, 1, seq::kMaxSteps));
      break;
    }
    case kStepSize: t.stepTicks = division(t.stepTicks); break;
    case kMute: t.muted = !t.muted; break;
    case kSolo: t.solo = !t.solo; break;
    case kArp:
      t.arp.mode = static_cast<seq::ArpMode>(wrap(static_cast<int>(t.arp.mode) + d, 6));
      break;
    case kArpRate: t.arp.rateTicks = division(t.arp.rateTicks); break;
    case kArpOctaves: t.arp.octaves = static_cast<uint8_t>(step(t.arp.octaves, 1, 1, 1, 4)); break;
    case kArpGate: t.arp.gate = static_cast<uint8_t>(step(t.arp.gate, 5, 25, 10, 100)); break;
    case kTranspose: fx.transpose = static_cast<int8_t>(step(fx.transpose, 1, 12, -24, 24)); break;
    case kChord:
      fx.chord = static_cast<seq::ChordGen>(
          wrap(static_cast<int>(fx.chord) + d, static_cast<int>(seq::ChordGen::kCount)));
      break;
    case kScale:
      fx.scale = static_cast<seq::Scale>(
          wrap(static_cast<int>(fx.scale) + d, static_cast<int>(seq::Scale::kCount)));
      break;
    case kRoot: fx.scaleRoot = static_cast<uint8_t>(wrap(fx.scaleRoot + d, 12)); break;
    case kEchoRepeats:
      fx.echoRepeats = static_cast<uint8_t>(step(fx.echoRepeats, 1, 4, 0, 8));
      break;
    case kEchoTime: fx.echoTicks = division(fx.echoTicks); break;
    case kEchoDecay: fx.echoDecay = static_cast<uint8_t>(step(fx.echoDecay, 5, 25, 10, 100)); break;
    case kHumanizeTime:
      fx.humanizeTicks = static_cast<uint8_t>(step(fx.humanizeTicks, 1, 6, 0, 24));
      break;
    case kHumanizeVelocity:
      fx.humanizeVelocity = static_cast<uint8_t>(step(fx.humanizeVelocity, 1, 10, 0, 40));
      break;
    case kVelocity:
      fx.curve = static_cast<seq::VelocityCurve>(wrap(static_cast<int>(fx.curve) + d, 4));
      break;
    case kVelocityAmount:
      fx.curveAmount = static_cast<uint8_t>(step(fx.curveAmount, 1, 10, 0, 127));
      break;
    default: return;
  }
  seq_.edited();
}

bool TrackScreen::onKey(const KeyAction& key, App& app) {
  SeqMode::Lock lock(seq_);
  ListRow rows[kRows];
  build(rows);
  if (moveSelection(key, rows, kRows, selected_)) return true;
  if (selected_ == kModulators && key.action == Action::Enter) {
    app.push(&mods_);
    return true;
  }
  int d = directionOf(key);
  if (key.action == Action::Enter) d = 1;
  if (key.action == Action::Char && key.ch == ' ') {
    seq_.togglePlay();
    return true;
  }
  if (d == 0) return false;
  change(selected_, d, key.big);
  return true;
}

void TrackScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  ListRow rows[kRows];
  build(rows);
  drawList(canvas, body.inset(2), rows, kRows, selected_, scroll_);
}

// ---- Track modulators ----

int TrackModsScreen::build(ListRow* rows, int* ids) {
  const seq::Track& t = seq_.project().tracks[seq_.track()];
  const seq::CcMod& m = t.mods[mod_];
  int n = 0;
  auto add = [&](int id, const char* label) -> ListRow& {
    rows[n] = ListRow{};
    rows[n].label = label;
    ids[n] = id;
    return rows[n++];
  };
  ListRow& which = add(kMod, "Modulator");
  std::snprintf(which.value, sizeof(which.value), "T%d  %d of %d", seq_.track() + 1, mod_ + 1,
                seq::kCcMods);
  which.valueColor = kAccent;
  ListRow& now = add(kNow, "  Now");
  now.info = true;
  const int v = m.source == seq::ModSource::Off ? -1 : seq_.sequencer().modValue(
                                                          static_cast<uint8_t>(seq_.track()),
                                                          static_cast<uint8_t>(mod_));
  if (v >= 0) {
    std::snprintf(now.value, sizeof(now.value), "%d", v);
    now.bar = static_cast<float>(v) / 127.0f;
  } else {
    std::snprintf(now.value, sizeof(now.value), "-");
    now.valueColor = kTextDim;
  }
  n = addSourceRow(m, rows, ids, n);
  ListRow& channel = add(kChannel, "Channel");
  if (m.channel < 0) {
    std::snprintf(channel.value, sizeof(channel.value), "Track's (%d)", t.channel + 1);
  } else {
    std::snprintf(channel.value, sizeof(channel.value), "%d", m.channel + 1);
  }
  ListRow& cc = add(kCc, "CC");
  formatCc(t.profile, m.cc, cc.value, sizeof(cc.value));
  n = addPolarityRow(m, rows, ids, n);
  std::snprintf(add(kLow, rangeLabel(m, false)).value, sizeof(rows[0].value), "%d", m.low);
  ListRow& second = add(kHigh, rangeLabel(m, true));
  if (m.bipolar) {
    formatDepth(m.depth, second.value, sizeof(second.value));
  } else {
    std::snprintf(second.value, sizeof(second.value), "%d", m.high);
  }
  n = addSourceSettings(m, rows, ids, n);
  if (m.source == seq::ModSource::Off) {
    for (int i = 0; i < n; ++i) {
      if (ids[i] != kMod && ids[i] != kRowSource) rows[i].valueColor = kTextDim;
    }
  }
  return n;
}

void TrackModsScreen::change(int id, int d, bool big) {
  seq::CcMod& m = seq_.project().tracks[seq_.track()].mods[mod_];
  auto step = [&](int v, int small, int large, int lo, int hi) {
    return std::clamp(v + d * (big ? large : small), lo, hi);
  };
  if (!changeSourceRow(m, id, d, big)) {
    switch (id) {
      case kMod: mod_ = wrap(mod_ + d, seq::kCcMods); return;
      // Track's channel, then 1 to 16.
      case kChannel: m.channel = static_cast<int8_t>(wrap(m.channel + 1 + d, 17) - 1); break;
      case kCc: m.cc = static_cast<uint8_t>(step(m.cc, 1, 10, 0, 127)); break;
      case kLow: changeRange(m, false, d, big); break;
      case kHigh: changeRange(m, true, d, big); break;
      default: return;
    }
  }
  seq_.edited();
}

bool TrackModsScreen::onKey(const KeyAction& key, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  ListRow rows[kMaxRows];
  int ids[kMaxRows];
  const int n = build(rows, ids);
  selected_ = std::min(selected_, n - 1);
  if (moveSelection(key, rows, n, selected_)) return true;
  if (key.action == Action::Char && key.ch == ' ') {
    seq_.togglePlay();
    return true;
  }
  int d = directionOf(key);
  if (key.action == Action::Enter) d = 1;
  if (d == 0) return false;
  change(ids[selected_], d, key.big);
  return true;
}

void TrackModsScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  ListRow rows[kMaxRows];
  int ids[kMaxRows];
  const int n = build(rows, ids);
  selected_ = std::min(selected_, n - 1);
  drawList(canvas, body.inset(2), rows, n, selected_, scroll_);
}

// ---- Mixer ----

bool MixerScreen::onKey(const KeyAction& key, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  seq::Project& p = seq_.project();
  const int t = seq_.track();
  switch (key.action) {
    case Action::Left:
    case Action::Up:
      seq_.setTrack(wrap(t - 1, seq::kTracks));
      return true;
    case Action::Right:
    case Action::Down:
      seq_.setTrack(wrap(t + 1, seq::kTracks));
      return true;
    case Action::Inc:
    case Action::Dec: {
      // The level of the sound this track plays, which may be a lower track's on its channel.
      const int owner = seq_.synthSoundTrack(t);
      if (owner < 0) return true;
      uint8_t& level = p.tracks[owner].synthLevel;
      level = static_cast<uint8_t>(std::clamp(
          level + (key.action == Action::Inc ? 1 : -1) * (key.big ? 25 : 5), 0, 100));
      seq_.applySynth();
      seq_.edited();
      return true;
    }
    case Action::Char:
      if (!key.pressed) return false;
      if (key.ch == ' ') {
        seq_.togglePlay();
      } else if (key.ch == 'm') {
        seq_.toggleMute(t);
      } else if (key.ch == 's') {
        seq_.toggleSolo(t);
      } else if (key.ch >= '1' && key.ch <= '8') {
        seq_.setTrack(key.ch - '1');
      } else {
        return false;
      }
      return true;
    default:
      return false;
  }
}

void MixerScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  (void)app;
  SeqMode::Lock lock(seq_);
  const seq::Project& p = seq_.project();
  char text[32];
  const int colW = (Canvas::kWidth - 2 * kMargin) / seq::kTracks;
  const int top = body.y + 14;
  const int faderH = 52;
  for (int t = 0; t < seq::kTracks; ++t) {
    const seq::Track& track = p.tracks[t];
    const int x = kMargin + t * colW;
    const bool selected = t == seq_.track();
    const bool silent = p.silenced(t);
    const int owner = seq_.synthSoundTrack(t);
    if (selected) canvas.fillRect(x, body.y + 1, colW - 1, faderH + 37, kPanel);
    // Level, as a percent, above the fader.
    if (owner >= 0) {
      std::snprintf(text, sizeof(text), "%d", p.tracks[owner].synthLevel);
    } else {
      std::snprintf(text, sizeof(text), "MIDI");
    }
    canvas.text({x, body.y + 3, colW - 1, 9}, text, owner >= 0 ? kText : kLine, Font::Small,
                Align::Center);
    const Rect slot{x + colW / 2 - 2, top, 4, faderH};
    canvas.fillRect(slot, owner >= 0 ? kBlack : kPanelHi);
    if (owner >= 0) {
      const int h = faderH * p.tracks[owner].synthLevel / 100;
      canvas.fillRect(slot.x, slot.bottom() - h, slot.w, h,
                      silent ? kLine : (selected ? kAccent : kAccentDim));
    }
    std::snprintf(text, sizeof(text), "%d", t + 1);
    canvas.text({x, top + faderH + 3, colW - 1, 9}, text, selected ? kAccent : kTextDim,
                Font::Small, Align::Center);
    const char* state = track.solo ? "S" : (track.muted ? "M" : "");
    canvas.text({x, top + faderH + 13, colW - 1, 9}, state, track.solo ? kInfo : kWarn,
                Font::Small, Align::Center);
  }
  // What the selected track plays.
  const int t = seq_.track();
  const seq::Track& track = p.tracks[t];
  const int owner = seq_.synthSoundTrack(t);
  if (owner < 0) {
    std::snprintf(text, sizeof(text), "T%d %s ch%d", t + 1, outputName(track.profile),
                  track.channel + 1);
  } else if (owner != t) {
    std::snprintf(text, sizeof(text), "T%d plays T%d's sound", t + 1, owner + 1);
  } else {
    std::snprintf(text, sizeof(text), "T%d %s", t + 1, seq_.trackSoundName(t));
  }
  canvas.text(kMargin, body.bottom() - 10, text, kTextDim, Font::Small,
              Canvas::kWidth - 2 * kMargin);
}

// ---- Project ----

void ProjectScreen::build(ListRow* rows, App& app) {
  if (!sizesRead_ || app.now() - sizesReadAt_ >= 1000) {
    for (int i = 1; i <= kProjectSlots; ++i) slotSizes_[i] = seq_.slotSize(i);
    sizesReadAt_ = app.now();
    sizesRead_ = true;
  }
  static const char* const kLabels[kRows] = {
      "Tempo",          "Swing",           "Clock",         "Synth FX",
      "Pattern",        "Pattern length",  "Copy pattern to", "Clear pattern",
      "Slot",           "  Save to slot",  "  Load slot",   "Save to SD card",
      "Open from SD card", "New project"};
  for (int i = 0; i < kRows; ++i) {
    rows[i] = ListRow{};
    rows[i].label = kLabels[i];
  }
  SeqMode::Lock lock(seq_);
  const seq::Project& p = seq_.project();
  formatBpm(p.bpmHundredths, rows[kTempo].value, sizeof(rows[kTempo].value));
  if (p.externalClock) rows[kTempo].valueColor = kTextDim;
  if (p.swing > seq::kMinSwing) {
    std::snprintf(rows[kSwing].value, sizeof(rows[kSwing].value), "%d%%", p.swing);
  } else {
    std::snprintf(rows[kSwing].value, sizeof(rows[kSwing].value), "Off");
    rows[kSwing].valueColor = kTextDim;
  }
  std::snprintf(rows[kClock].value, sizeof(rows[kClock].value), "%s",
                p.externalClock ? "External" : "Internal");
  std::snprintf(rows[kSynthFx].value, sizeof(rows[kSynthFx].value), "%s", seq_.synthFxName());
  const int queued = seq_.sequencer().queuedPattern();
  if (queued >= 0) {
    std::snprintf(rows[kPattern].value, sizeof(rows[kPattern].value), "%02d > %02d",
                  seq_.pattern() + 1, queued + 1);
  } else {
    std::snprintf(rows[kPattern].value, sizeof(rows[kPattern].value), "%02d",
                  seq_.pattern() + 1);
  }
  const int bars = p.patternTicks[seq_.pattern()] / (seq::kPpqn * 4);
  std::snprintf(rows[kPatternLength].value, sizeof(rows[kPatternLength].value),
                bars == 1 ? "%d bar" : "%d bars", bars);
  rows[kCopyPattern].opens = true;
  rows[kClearPattern].opens = true;
  std::snprintf(rows[kSlot].value, sizeof(rows[kSlot].value), "%d  %s", slot_,
                slotSizes_[slot_] < 0 ? "empty" : "saved");
  rows[kSlot].valueColor = slotSizes_[slot_] < 0 ? kTextDim : kGood;
  rows[kSave].opens = true;
  rows[kLoad].opens = true;
  if (slotSizes_[slot_] < 0) rows[kLoad].valueColor = kTextDim;
  rows[kSdSave].opens = true;
  if (seq_.sdName()[0]) {
    std::snprintf(rows[kSdSave].value, sizeof(rows[kSdSave].value), "%s", seq_.sdName());
    rows[kSdSave].valueColor = kTextDim;
  }
  rows[kSdOpen].opens = true;
  rows[kNew].opens = true;
}

bool ProjectScreen::onKey(const KeyAction& key, App& app) {
  ListRow rows[kRows];
  build(rows, app);
  if (moveSelection(key, rows, kRows, selected_)) return true;
  if (key.action == Action::Char && key.ch == ' ') {
    seq_.togglePlay();
    return true;
  }
  if (key.action == Action::Char && key.ch == 't') {
    seq_.tap();
    return true;
  }
  const int d = directionOf(key);
  const bool enter = key.action == Action::Enter;
  if (d == 0 && !enter) return false;
  // SeqMode takes the lock itself where it needs it. Saving and loading must not be
  // called with it held, or the sequencer would wait on the flash.
  seq::Project& p = seq_.project();
  char text[40];
  switch (selected_) {
    case kTempo:
      if (d) seq_.setBpm(static_cast<int>(p.bpmHundredths) + d * (key.big ? 1000 : 100));
      break;
    case kSwing:
      if (d) seq_.setSwing(p.swing + d * (key.big ? 5 : 1));
      break;
    case kClock: seq_.setExternalClock(!p.externalClock); break;
    case kSynthFx:
      seq_.stepSynthFx(d ? d : 1);
      break;
    case kPattern: seq_.queuePattern(seq_.pattern() + (d ? d : 1)); break;
    case kPatternLength: {
      SeqMode::Lock lock(seq_);
      const int bars = p.patternTicks[seq_.pattern()] / (seq::kPpqn * 4);
      p.patternTicks[seq_.pattern()] =
          static_cast<uint16_t>(std::clamp(bars + (d ? d : 1), 1, 8) * seq::kPpqn * 4);
      seq_.edited();
      break;
    }
    case kCopyPattern:
      if (enter) app.editText("Copy to pattern", "", this, kCopyPattern, 2);
      break;
    case kClearPattern:
      if (enter) {
        std::snprintf(text, sizeof(text), "Clear pattern %02d?", seq_.pattern() + 1);
        app.confirm(text, this, kClearPattern);
      }
      break;
    case kSlot: slot_ = wrap(slot_ - 1 + (d ? d : 1), kProjectSlots) + 1; break;
    case kSave:
      if (!enter) break;
      if (slotSizes_[slot_] >= 0) {
        std::snprintf(text, sizeof(text), "Overwrite slot %d?", slot_);
        app.confirm(text, this, kSave);
      } else {
        onConfirm(kSave, app);
      }
      break;
    case kLoad:
      if (!enter) break;
      if (slotSizes_[slot_] < 0) {
        std::snprintf(text, sizeof(text), "Slot %d is empty", slot_);
        app.toast(text);
      } else {
        std::snprintf(text, sizeof(text), "Replace this project with slot %d?", slot_);
        app.confirm(text, this, kLoad);
      }
      break;
    case kSdSave:
      if (enter) sdSaver_.ask(app, this, kSdSave);
      break;
    case kSdOpen:
      if (enter) sdList_.open(app);
      break;
    case kNew:
      if (enter) app.confirm("Start a new project?", this, kNew);
      break;
    default:
      break;
  }
  return true;
}

void ProjectScreen::onText(int id, const char* text, App& app) {
  if (id == kSdSave) sdSaver_.onText(text, app, this, kSdSave);
  if (id == kCopyPattern) {
    const int n = std::atoi(text);
    if (n < 1 || n > seq::kPatterns) {
      app.toast("Patterns are 1 to 16");
    } else if (n - 1 == seq_.pattern()) {
      app.toast("That's this pattern");
    } else {
      copyTo_ = n - 1;
      copyPatternTo(seq_, copyTo_, app, this, kCopyPattern);
    }
  }
}

void ProjectScreen::onConfirm(int id, App& app) {
  char text[32];
  switch (id) {
    case kCopyPattern:
      if (copyTo_ >= 0) finishCopyPatternTo(seq_, copyTo_, app);
      break;
    case kClearPattern:
      seq_.clearPattern();
      app.toast("Pattern cleared");
      break;
    case kSave:
      std::snprintf(text, sizeof(text), seq_.saveSlot(slot_) ? "Saved to slot %d" :
                                                               "Couldn't save slot %d",
                    slot_);
      app.toast(text);
      sizesRead_ = false;
      break;
    case kLoad:
      std::snprintf(text, sizeof(text), seq_.loadSlot(slot_) ? "Loaded slot %d" :
                                                               "Couldn't load slot %d",
                    slot_);
      app.toast(text);
      break;
    case kSdSave:
      sdSaver_.save(app);
      break;
    case kNew:
      seq_.newProject();
      app.toast("New project");
      break;
    default:
      break;
  }
}

void ProjectScreen::draw(Canvas& canvas, const Rect& body, App& app) {
  ListRow rows[kRows];
  build(rows, app);
  drawList(canvas, body.inset(2), rows, kRows, selected_, scroll_);
}

}  // namespace ui
