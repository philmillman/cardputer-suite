#pragma once
#include <cstdint>

#include "sistra/backend.h"
#include "ui/screen.h"

namespace sistra {

// Where Enter-with-Shift on a sample sends it: the selected track, once there is one.
class SampleTarget {
 public:
  virtual ~SampleTarget() = default;
  // Sets the selected track's sample. `path` is under kSamplesFolder.
  virtual void assignSample(const char* path, uint16_t rate, ui::App& app) = 0;
  // "Track 3", for the hint line.
  virtual const char* targetName() const = 0;
};

// /samples on the SD card. Folders open with Enter and close with Back; Enter on a WAV
// loads it into the pool if it isn't there yet, then plays it. Shift+Enter loads it onto
// the selected track. `q` switches what new loads keep: full quality at 32kHz or twice
// the length at 16kHz.
class SamplesScreen : public ui::Screen {
 public:
  static constexpr int kMaxFiles = 96;

  explicit SamplesScreen(Backend& backend) : backend_(backend) {}

  const char* title() const override { return "Samples"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onHide(ui::App& app) override;

  void setTarget(SampleTarget* target) { target_ = target; }
  // Reads the folder again, e.g. once the SD card is mounted.
  void refresh();
  const char* folder() const { return folder_; }
  uint16_t rate() const { return rate_; }

 private:
  void open(const char* folder);
  void choose(ui::App& app, bool assign);
  // The selected file's path under kSamplesFolder.
  void selectedPath(char* out, int size) const;
  // The selected file's pool entry at the chosen rate, or -1.
  int poolIndexOf(int file) const;

  Backend& backend_;
  SampleTarget* target_ = nullptr;
  char folder_[kPathLength] = "";
  FileInfo files_[kMaxFiles];
  int count_ = -1;  // -1: not read yet, or can't be
  bool listed_ = false;
  int selected_ = 0;
  int scroll_ = 0;
  uint16_t rate_ = kSampleRate;
  // What to do when the running load finishes.
  bool waiting_ = false;
  bool assignAfter_ = false;
  char pending_[kPathLength] = "";
  int playing_ = -1;  // file index being previewed
};

}  // namespace sistra
