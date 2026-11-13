#pragma once
#include <cstdint>

#include "cards/model.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace cards {

constexpr const char* kProductName = "Workshop Cardputer";
constexpr const char* kVersion = "0.1.0-dev";
// The word in the header's pill.
constexpr const char* kBadge = "WS";

// Draws `text` in `area`, breaking lines at spaces, in the small font. Returns the y just
// below the last line. Text that doesn't fit the area is cut off at its bottom.
int drawWrapped(ui::Canvas& canvas, const ui::Rect& area, const char* text, uint8_t color);

// "212K", "3.9M", "16M": a file size in three or four characters.
void formatBytes(uint32_t bytes, char* out, int size);

// Walks through writing one firmware to the card in a Computer. Pushed over a page.
//
//   Connect  The Computer isn't in its boot ROM yet. Shows how to get it there: take the
//            card out, tap reset, plug it in. Moves on by itself when it appears.
//   Insert   It is. Asks for the card to go in the slot, and Enter to go on. Goes back
//            to Connect if the Computer leaves.
//   (ask)    Enter asks "Erase the card and write this?" and a yes starts the job.
//   Working  Shows the phase, a bar and a percentage. Takes every key, so nothing can
//            leave the screen while a card is half written.
//   Done     Enter or Back leaves.
//   Failed   Says what went wrong and what to do. Enter starts again; Back leaves.
class WriteScreen : public ui::Screen {
 public:
  explicit WriteScreen(Model& model) : model_(model) {}

  // Call before pushing: what to write, and what to call it on the screen.
  void begin(const WriteSource& source, const char* name, uint32_t bytes);

  const char* title() const override { return "Write card"; }
  bool overlay() const override { return step_ == Step::Working; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

  enum class Step : uint8_t { Connect, Insert, Working, Done, Failed };
  Step step() const { return step_; }
  // What begin() was given.
  const WriteSource& source() const { return source_; }
  const char* name() const { return name_; }
  uint32_t bytes() const { return bytes_; }

 private:
  void drawConnect(ui::Canvas& canvas, const ui::Rect& body, ui::App& app);
  void drawInsert(ui::Canvas& canvas, const ui::Rect& body);
  void drawWorking(ui::Canvas& canvas, const ui::Rect& body);
  void drawDone(ui::Canvas& canvas, const ui::Rect& body);
  void drawFailed(ui::Canvas& canvas, const ui::Rect& body);

  Model& model_;
  WriteSource source_;
  char name_[40] = "";
  uint32_t bytes_ = 0;
  Step step_ = Step::Connect;
  JobStatus job_;
};

// The user's own UF2 files from the SD card. Enter on one opens the WriteScreen for it.
class FilesScreen : public ui::Screen {
 public:
  FilesScreen(Model& model, WriteScreen& write) : model_(model), write_(write) {}

  const char* title() const override { return "Files"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  Model& model_;
  WriteScreen& write_;
  int selected_ = 0;
  int scroll_ = 0;
};

// How to get a Computer into its boot ROM, for reading at leisure.
class HelpScreen : public ui::Screen {
 public:
  const char* title() const override { return "Connecting"; }
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
};

// What's on the other end of the cable, and what can be done to it.
class ComputerScreen : public ui::Screen {
 public:
  explicit ComputerScreen(Model& model) : model_(model) {}

  const char* title() const override { return "Computer"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

 private:
  enum Row { kLink, kHelp, kRestart, kRowCount };
  void build(ui::ListRow* rows);

  Model& model_;
  int selected_ = kHelp;
  int scroll_ = 0;
  HelpScreen help_;
};

// Brightness, SD card, battery, memory, and the way back to the ESP32's own flasher.
class SystemPage : public ui::Screen {
 public:
  const char* title() const override { return "System"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

 private:
  enum Row { kBrightness, kSdCard, kBattery, kMemory, kBlock, kFlasher, kVersionRow, kRowCount };
  void build(ui::App& app, ui::ListRow* rows);

  int selected_ = kBrightness;
  int scroll_ = 0;
};

}  // namespace cards
