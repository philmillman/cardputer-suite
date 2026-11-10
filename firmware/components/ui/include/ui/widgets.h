#pragma once
#include <cstdint>

#include "ui/battery.h"
#include "ui/canvas.h"
#include "ui/keys.h"
#include "ui/theme.h"

namespace ui {

// A row in a list of settings or actions.
struct ListRow {
  const char* label = "";
  char value[28] = "";
  float bar = -1.0f;  // 0..1 draws a bar under the value; negative draws none
  uint8_t valueColor = kText;
  bool opens = false;  // shows a '>' because Enter opens something
  bool info = false;   // can't be selected
};

constexpr int kListRowHeight = 13;

// Draws `rows` in `area`, scrolling to keep `selected` in view.
void drawList(Canvas& canvas, const Rect& area, const ListRow* rows, int count, int selected,
              int& scroll);

void drawBar(Canvas& canvas, const Rect& r, float fraction, uint8_t fill, uint8_t track);

// A box with a title strip, for dialogs and grouped info.
void drawPanel(Canvas& canvas, const Rect& r, const char* title, uint8_t titleColor);

// Green, then amber below 40%, then red below 15%.
uint8_t batteryColor(int percent);
// A battery icon ending at `right` and centred on `centerY`. On battery it's filled to
// `percent`, with the number to its left. Charging, it holds a yellow lightning bolt, and
// switched off a blue plug, with no number. Returns the width it took.
int drawBattery(Canvas& canvas, int right, int centerY, int percent, BatteryState state);

// Moves a selection through a list, skipping info rows. Returns true if the key was used.
bool moveSelection(const KeyAction& key, const ListRow* rows, int count, int& selected);
// The first selectable row at or after `from`.
int firstSelectable(const ListRow* rows, int count, int from = 0);

}  // namespace ui
