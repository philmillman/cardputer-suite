#pragma once
#include <cstdint>

#include "sistra/studio.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace sistra {

// Records the built-in mic, or Sistra's own output for resampling, to a new WAV in
// /samples/rec. Enter starts and stops; once it's saved, Enter plays it and Shift+Enter
// puts it on the selected track. Recording the output starts the pattern too.
class RecordScreen : public ui::Screen {
 public:
  explicit RecordScreen(Studio& studio) : studio_(studio) {}
  const char* title() const override { return "Record"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

  enum Row { kSource, kGain, kStart, kRowCount };
  const char* lastFile() const { return last_; }

 private:
  void build(ui::ListRow* rows);
  void begin(ui::App& app);
  void useLast(ui::App& app, bool assign);

  Studio& studio_;
  int selected_ = kSource;
  int scroll_ = 0;
  RecordSource source_ = RecordSource::Mic;
  uint8_t gainDb_ = 24;
  bool onSound_ = false;
  bool recordingJob_ = false;  // the job running is our recording
  bool importing_ = false;     // loading the last recording into the pool
  bool assignAfter_ = false;
  char last_[kPathLength] = "";
  uint32_t lastFrames_ = 0;
  float level_ = 0.0f;  // the meter, falling slowly
  float hold_ = 0.0f;
  uint32_t holdUntil_ = 0;
  uint32_t clipUntil_ = 0;
};

}  // namespace sistra
