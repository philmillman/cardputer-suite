#pragma once
#include <cstdint>

#include "ui/lfo_mode.h"
#include "ui/screen.h"
#include "ui/widgets.h"

namespace ui {

// The 16 slots, 8 at a time, each with its CC and a live value bar.
class LfoSlotsScreen : public Screen {
 public:
  explicit LfoSlotsScreen(LfoMode& lfo) : lfo_(lfo) {}
  const char* title() const override { return "Slots"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  LfoMode& lfo_;
};

// Everything about the selected slot.
class LfoEditScreen : public Screen {
 public:
  explicit LfoEditScreen(LfoMode& lfo) : lfo_(lfo) {}
  const char* title() const override { return "Edit"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;

 private:
  enum Row {
    kSlot,
    kValue,
    kSource,
    kSynth,
    kChannel,
    kCc,
    kLow,
    kHigh,
    kShape,
    kPeriod,
    kPhase,
    kRetrigger,
    kTrigger,
    kOneShot,
    kAttack,
    kDecay,
    kSustain,
    kRelease,
    kRowCount,
  };
  int build(ListRow* rows, int* ids);
  void change(int id, int direction, bool big);
  LfoMode& lfo_;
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

// Tempo, clock, and how notes and CCs come in and go out.
class LfoClockScreen : public Screen {
 public:
  explicit LfoClockScreen(LfoMode& lfo) : lfo_(lfo) {}
  const char* title() const override { return "Clock"; }
  bool onKey(const KeyAction& key, App& app) override;
  void draw(Canvas& canvas, const Rect& body, App& app) override;
  void onConfirm(int id, App& app) override;

 private:
  enum Row { kTempo, kClock, kTransport, kSendClock, kRate, kInput, kReset, kRows };
  void build(ListRow* rows);
  LfoMode& lfo_;
  int selected_ = 0;
  int scroll_ = 0;
};

}  // namespace ui
