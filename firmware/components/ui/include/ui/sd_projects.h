#pragma once
#include <memory>

#include "ui/screen.h"
#include "ui/seq_mode.h"

namespace ui {

// Projects on the SD card, as the Sequencer's and LFO mode's Project pages show them.

// The projects on the card. Enter opens one, after a confirm.
class SdProjectListScreen : public Screen {
 public:
  static constexpr int kMax = 48;
  // `empty` is what it says when the folder has none.
  SdProjectListScreen(SdProjectOwner& owner, const char* empty) : owner_(owner), empty_(empty) {}
  const char* title() const override { return "SD card"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;
  // Reads the folder and pushes this screen.
  void open(App& app);

 private:
  SdProjectOwner& owner_;
  const char* empty_;
  std::unique_ptr<SeqBackend::SdName[]> names_;  // made the first time it opens
  int count_ = -1;  // -1: no card
  int selected_ = 0;
  int scroll_ = 0;
};

// Asks for a name, asks again before replacing another project, and saves. The screen using
// it passes on its onText() and onConfirm() for the `id` it asked with.
class SdProjectSaver {
 public:
  explicit SdProjectSaver(SdProjectOwner& owner) : owner_(owner) {}
  void ask(App& app, Screen* screen, int id);
  void onText(const char* text, App& app, Screen* screen, int id);
  void save(App& app);

 private:
  SdProjectOwner& owner_;
  char pendingName_[kSdNameLength + 1] = "";  // waiting on an overwrite confirm
};

}  // namespace ui
