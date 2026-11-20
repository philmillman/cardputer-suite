#include "sistra/record_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "ui/app.h"
#include "ui/theme.h"

namespace sistra {
namespace {

// About -30dB: a tap on the table starts it, the room's hum doesn't.
constexpr float kThreshold = 0.03f;

void formatTime(uint32_t frames, char* out, size_t size) {
  const uint32_t tenths = frames / (kSampleRate / 10);
  std::snprintf(out, size, "%lu.%lus", static_cast<unsigned long>(tenths / 10),
                static_cast<unsigned long>(tenths % 10));
}

}  // namespace

void RecordScreen::build(ui::ListRow* rows) {
  for (int i = 0; i < kRowCount; ++i) rows[i] = ui::ListRow{};
  rows[kSource].label = "Record";
  std::snprintf(rows[kSource].value, sizeof(rows[0].value), "%s",
                source_ == RecordSource::Mic ? "The mic" : "The output");
  rows[kGain].label = "Mic gain";
  std::snprintf(rows[kGain].value, sizeof(rows[0].value), "+%d dB", gainDb_);
  rows[kGain].bar = static_cast<float>(gainDb_) / 30.0f;
  if (source_ != RecordSource::Mic) rows[kGain].valueColor = ui::kLine;
  rows[kStart].label = "Starts";
  std::snprintf(rows[kStart].value, sizeof(rows[0].value), "%s",
                onSound_ ? "On a sound" : "At once");
}

void RecordScreen::begin(ui::App& app) {
  Backend& b = studio_.backend();
  if (source_ == RecordSource::Mic && !b.hasMic()) {
    app.toast("No mic input on this board");
    return;
  }
  if (!b.sdReady()) {
    app.toast("No SD card to record to");
    return;
  }
  if (b.job().state == JobState::Running) {
    app.toast("Still loading");
    return;
  }
  if (!b.startRecording(source_, onSound_ ? kThreshold : 0.0f)) {
    app.toast("Can't record now");
    return;
  }
  recordingJob_ = true;
  // Resampling the output: start the pattern with it.
  if (source_ == RecordSource::Output && !studio_.player().playing()) studio_.togglePlay();
}

void RecordScreen::useLast(ui::App& app, bool assign) {
  if (!last_[0]) return;
  Backend& b = studio_.backend();
  const int index = b.pool().findPath(hashText(last_), kSampleRate);
  if (index >= 0) {
    if (assign) {
      studio_.assignSample(last_, kSampleRate, app);
    } else {
      b.preview(sampleRef(b.pool(), index));
    }
    return;
  }
  // Into the pool first.
  uint32_t keep[kProjectSamples];
  int kept = 0;
  for (const SampleSlot& slot : studio_.project().samples) {
    if (slot.used()) keep[kept++] = hashText(slot.path);
  }
  // Size and time don't matter for a file only just written: any copy is this one.
  if (!b.startImport(last_, lastFrames_ * 2 + kWavHeaderBytes, 0, kSampleRate, keep, kept)) {
    app.toast("Can't load now");
    return;
  }
  importing_ = true;
  assignAfter_ = assign;
}

bool RecordScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  build(rows);
  Backend& b = studio_.backend();
  const Capture::State state = b.recordState();
  const bool busy = state != Capture::State::Idle;
  if (!busy && ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  if (!busy && (key.action == ui::Action::Inc || key.action == ui::Action::Dec ||
                key.action == ui::Action::Left || key.action == ui::Action::Right)) {
    const int d = key.action == ui::Action::Inc || key.action == ui::Action::Right ? 1 : -1;
    if (selected_ == kSource) {
      source_ = source_ == RecordSource::Mic ? RecordSource::Output : RecordSource::Mic;
      b.listen(source_);
    } else if (selected_ == kGain) {
      gainDb_ = static_cast<uint8_t>(std::max(0, std::min(30, gainDb_ + d * 3)));
      b.setMicGain(gainDb_);
    } else if (selected_ == kStart) {
      onSound_ = !onSound_;
    }
    return true;
  }
  if (key.action == ui::Action::Enter) {
    if (busy) {
      b.stopRecording();
    } else if (key.shift || !last_[0] || lastFrames_ == 0) {
      if (key.shift && last_[0]) {
        useLast(app, true);
      } else {
        begin(app);
      }
    } else {
      useLast(app, false);
    }
    return true;
  }
  if (key.action == ui::Action::Char && key.pressed) {
    if (key.ch == 'r') {
      if (busy) {
        b.stopRecording();
      } else {
        begin(app);
      }
      return true;
    }
    if (key.ch == ' ') {
      studio_.togglePlay();
      return true;
    }
  }
  return false;
}

void RecordScreen::tick(uint32_t nowMs, ui::App& app) {
  Backend& b = studio_.backend();
  b.listen(source_);
  // The meter falls about 20dB a second, and holds its peak a moment.
  const float peak = b.takeInputPeak();
  level_ = std::max(peak, level_ * 0.85f);
  if (peak >= hold_ || nowMs > holdUntil_) {
    hold_ = peak;
    holdUntil_ = nowMs + 800;
  }
  if (peak > 0.98f) clipUntil_ = nowMs + 1500;

  const JobStatus job = b.job();
  if (recordingJob_ && job.state == JobState::Done) {
    recordingJob_ = false;
    b.clearJob();
    if (job.result == ImportResult::Ok && job.done > 0) {
      std::snprintf(last_, sizeof(last_), "%s", job.label);
      lastFrames_ = static_cast<uint32_t>(job.done);
      char text[48];
      formatTime(lastFrames_, text, sizeof(text));
      char line[48];
      std::snprintf(line, sizeof(line), "Saved %s", text);
      app.toast(line);
    } else {
      app.toast(job.done == 0 ? "Nothing recorded" : "Couldn't save the recording", 2500);
    }
  }
  if (importing_ && job.state == JobState::Done) {
    importing_ = false;
    b.clearJob();
    if (job.result != ImportResult::Ok && job.result != ImportResult::AlreadyThere) {
      char text[40];
      std::snprintf(text, sizeof(text), "Can't load: %s", importResultText(job.result));
      app.toast(text, 2500);
    } else if (assignAfter_) {
      studio_.assignSample(last_, kSampleRate, app);
    } else {
      b.preview(sampleRef(b.pool(), job.poolIndex));
    }
  }
}

void RecordScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  Backend& b = studio_.backend();
  const Capture::State state = b.recordState();
  ui::ListRow rows[kRowCount];
  build(rows);
  const bool busy = state != Capture::State::Idle;
  ui::drawList(canvas, {body.x + 2, body.y + 2, body.w - 4, kRowCount * ui::kListRowHeight},
               rows, kRowCount, busy ? -1 : selected_, scroll_);

  // The meter: level, peak hold, and red when it clips.
  const int x = ui::kMargin;
  const int w = ui::Canvas::kWidth - 2 * ui::kMargin;
  const int meterY = body.y + 6 + kRowCount * ui::kListRowHeight;
  const bool clipping = app.now() < clipUntil_;
  canvas.fillRect(x, meterY, w, 12, ui::kBlack);
  const int lit = static_cast<int>(static_cast<float>(w - 2) * std::min(1.0f, level_));
  canvas.fillRect(x + 1, meterY + 1, lit, 10, clipping ? ui::kBad : (level_ > 0.7f ? ui::kWarn : ui::kGood));
  const int holdX = x + 1 + static_cast<int>(static_cast<float>(w - 3) * std::min(1.0f, hold_));
  canvas.vline(holdX, meterY + 1, 10, ui::kWhite);
  canvas.rect(x, meterY, w, 12, ui::kLine);
  if (clipping) canvas.text(x + w - 26, meterY + 2, "CLIP", ui::kWhite);

  // What's happening, in big letters.
  const int statusY = meterY + 16;
  char text[48];
  char time[16];
  uint8_t color = ui::kText;
  if (state == Capture::State::Armed) {
    std::snprintf(text, sizeof(text), "Waiting for a sound");
    color = ui::kWarn;
  } else if (state == Capture::State::Recording || state == Capture::State::Stopping) {
    formatTime(b.recordedFrames(), time, sizeof(time));
    std::snprintf(text, sizeof(text), "REC %s", time);
    color = ui::kBad;
    if ((app.now() / 400) % 2 == 0) canvas.fillRect(x, statusY + 4, 8, 8, ui::kBad);
  } else if (recordingJob_) {
    std::snprintf(text, sizeof(text), "Saving");
  } else if (last_[0]) {
    formatTime(lastFrames_, time, sizeof(time));
    const char* leaf = std::strrchr(last_, '/');
    char name[24];
    displayName(leaf ? leaf + 1 : last_, name, sizeof(name));
    std::snprintf(text, sizeof(text), "%s %s", name, time);
  } else {
    std::snprintf(text, sizeof(text), "Ready");
    color = ui::kTextDim;
  }
  canvas.text(x + (busy ? 12 : 0), statusY, text, color, ui::Font::Medium,
              w - (busy ? 12 : 0));
  const char* hint;
  if (busy) {
    hint = "Enter stops";
  } else if (last_[0]) {
    hint = "Enter plays  Shift+Enter to track";
  } else {
    hint = "Enter records";
  }
  canvas.text({x, body.bottom() - 10, w, 10}, hint, ui::kTextDim, ui::Font::Small, ui::Align::Left);
}

}  // namespace sistra
