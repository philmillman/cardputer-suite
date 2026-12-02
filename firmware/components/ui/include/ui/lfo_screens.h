#pragma once
#include <cstdint>
#include <memory>

#include "ui/lfo_mode.h"
#include "ui/mod_rows.h"
#include "ui/screen.h"
#include "ui/sd_projects.h"
#include "ui/setups.h"
#include "ui/widgets.h"

namespace ui {

class LfoPickerScreen;

// The 16 slots, 8 at a time, each with its CC and a live value bar.
class LfoSlotsScreen : public Screen {
 public:
  LfoSlotsScreen(LfoMode& lfo, LfoPickerScreen& picker) : lfo_(lfo), picker_(picker) {}
  const char* title() const override { return "Slots"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;

 private:
  enum { kConfirmClear = 1 };
  LfoMode& lfo_;
  LfoPickerScreen& picker_;
};

// Everything about the selected slot.
class LfoEditScreen : public Screen {
 public:
  LfoEditScreen(LfoMode& lfo, LfoPickerScreen& picker) : lfo_(lfo), picker_(picker) {}
  const char* title() const override { return "Edit"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  // Then the source's rows, from mod_rows.h.
  enum Row {
    kSlot,
    kValue,
    kSynth,
    kChannel,
    kCc,
    kLow,
    kHigh,
    kRowCount = 8 + kMaxSourceRows,
  };
  int build(ListRow* rows, int* ids);
  void change(int id, int direction, bool big);
  LfoMode& lfo_;
  LfoPickerScreen& picker_;
  int selected_ = 0;
  int scroll_ = 0;
};

// The selected slot's value over the last few seconds.
class LfoScopeScreen : public Screen {
 public:
  explicit LfoScopeScreen(LfoMode& lfo) : lfo_(lfo) {}
  const char* title() const override { return "Scope"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  LfoMode& lfo_;
};

// Tempo, clock, and which notes fire envelopes.
class LfoClockScreen : public Screen {
 public:
  explicit LfoClockScreen(LfoMode& lfo) : lfo_(lfo) {}
  const char* title() const override { return "Clock"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  enum Row { kTempo, kClock, kTransport, kSendClock, kInput, kRows };
  void build(ListRow* rows);
  LfoMode& lfo_;
  int selected_ = 0;
  int scroll_ = 0;
};

// Saving the whole rig to the SD card, opening one, and starting over.
class LfoProjectScreen : public Screen {
 public:
  explicit LfoProjectScreen(LfoMode& lfo) : lfo_(lfo) {}
  const char* title() const override { return "Project"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;
  void onText(int id, const char* text, App& app) override;

 private:
  enum Row { kSdSave, kSdOpen, kReset, kRows };
  void build(ListRow* rows);
  LfoMode& lfo_;
  SdProjectListScreen sdList_{lfo_, "No projects in baymud/lfos"};
  SdProjectSaver sdSaver_{lfo_};
  int selected_ = 0;
  int scroll_ = 0;
};

// A list pushed over the LFO pages, for the selected slot: a device, a CC from the device's
// chart grouped by section, or a ready-made setup to load from that slot on.
class LfoPickerScreen : public Screen {
 public:
  static constexpr int kMaxItems = DeviceMap::kMaxCcs + DeviceMap::kMaxSections;

  explicit LfoPickerScreen(LfoMode& lfo) : lfo_(lfo) {}
  // Each fills the list and pushes this screen.
  void openDevices(App& app);
  void openCcs(App& app);
  // The slot's device's setups, or a list of devices first when the slot has none.
  void openSetups(App& app);

  const char* title() const override { return title_; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;

  // For tests: what's listed, and what's selected.
  int itemCount() const { return count_; }
  int selected() const { return selected_; }

 private:
  enum class Kind : uint8_t { Device, Cc, SetupDevice, Setup };
  enum { kConfirmLoad = 1 };
  void show(App& app);
  bool listSetups(int profile, App& app);
  void pick(App& app);
  void load(App& app);
  void move(int direction);
  void fillRow(int item, ListRow& row, char* label, int labelSize);

  LfoMode& lfo_;
  Kind kind_ = Kind::Device;
  char title_[28] = "";
  // Profiles, setups, or chart entries; a section header is -1 - section.
  int16_t items_[kMaxItems] = {};
  int count_ = 0;
  int selected_ = 0;
  int scroll_ = 0;
  int profile_ = 0;  // the device whose CCs or setups are listed
  std::unique_ptr<SetupFile> setups_;
};

}  // namespace ui
