#pragma once
#include <cstdint>
#include <memory>

#include "cards/catalog.h"

namespace cards {

// One knob, jack or LED, as a card's info.yaml describes it. The text lives in the
// CardPanel it came from.
struct PanelItem {
  // c a knob or the switch (key z), i a jack in, o a jack out, l an LED.
  char section = 0;
  int16_t view = -1;  // -1 for the panel as it always is, else a view's number
  const char* key = "";          // main, x, cv_1, audio_out_l, LED0...
  const char* type = "";         // audio, cv, pulse, other, or ""
  const char* label = "";        // what the card calls it: "Chaos", "CC 34"
  const char* description = "";
};

// What the Computer's panel does with one card in it, read from panels.txt (catalog.h).
// A card may have views: one per switch position, or layouts of its own. Each view is the
// panel as it always is, with the view's own knobs, jacks and LEDs in place of those.
class CardPanel {
 public:
  static constexpr uint32_t kMaxBytes = 16384;
  static constexpr int kMaxViews = 8;
  static constexpr int kMaxSwitch = 4;

  CardPanel() = default;
  CardPanel(const CardPanel&) = delete;
  CardPanel& operator=(const CardPanel&) = delete;

  // Reads `card`'s block from panels.txt. False when it has none, the file can't be read,
  // or the block isn't that card's (an index and a panels.txt that don't belong together).
  bool read(const char* panelsPath, const CardDetail& card);
  // Takes a block's text as panels.txt has it, N line and all, for `cardId`.
  bool parse(const char* text, uint32_t length, const char* cardId);
  void clear();
  bool loaded() const { return text_ != nullptr; }

  // At least 1 once loaded: a card with no views has the one, named "Panel".
  int viewCount() const { return viewCount_ > 0 ? viewCount_ : 1; }
  const char* viewName(int view) const;
  // The view the site shows first.
  int defaultView() const { return defaultView_; }

  // The view's knobs, jacks and LEDs, in the order they are on the panel: knobs Main, X,
  // Y and the switch, the jacks in from the top, the jacks out, then the LEDs. Returns how
  // many, at most `max`.
  int items(int view, const PanelItem** out, int max) const;

  // The switch: up, middle, down and tap, as many as the card says something about.
  int switchCount() const { return switchCount_; }
  const char* switchPosition(int i) const { return switch_[i].position; }
  const char* switchText(int i) const { return switch_[i].text; }

 private:
  struct View {
    int number = 0;
    const char* id = "";
    const char* name = "";
  };
  struct Switch {
    const char* position = "";
    const char* text = "";
  };

  std::unique_ptr<char[]> text_;
  std::unique_ptr<PanelItem[]> items_;
  int itemCount_ = 0;
  View views_[kMaxViews];
  int viewCount_ = 0;
  int defaultView_ = 0;
  Switch switch_[kMaxSwitch];
  int switchCount_ = 0;
};

// What the Computer's panel calls a knob, jack or LED: "Main", "Knob X", "Switch",
// "Audio In 1", "CV Out 2", "LED 0". Anything it doesn't know is given back as it came.
const char* panelItemName(char section, const char* key);

}  // namespace cards
