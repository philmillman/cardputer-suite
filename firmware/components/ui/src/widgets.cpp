#include "ui/widgets.h"

#include <algorithm>
#include <cstdio>

namespace ui {

uint8_t batteryColor(int percent) {
  if (percent < 15) return kBad;
  if (percent < 40) return kWarn;
  return kGood;
}

int drawBattery(Canvas& canvas, int right, int centerY, int percent, BatteryState state) {
  constexpr int kBodyW = 15;
  constexpr int kBodyH = 8;
  constexpr int kNubW = 2;
  const int bodyX = right - kNubW - kBodyW;
  const int bodyY = centerY - kBodyH / 2;
  canvas.rect({bodyX, bodyY, kBodyW, kBodyH}, kTextDim);
  canvas.fillRect(bodyX + kBodyW, bodyY + 2, kNubW, kBodyH - 4, kTextDim);

  // Charging lifts the voltage, and switched off it isn't the battery's at all, so in
  // those states a symbol fills the icon instead of the level, and there's no number.
  static constexpr const char* kBolt[] = {"...##..", "..##...", ".#####.",
                                          "...##..", "..##...", ".##...."};
  static constexpr const char* kPlug[] = {"...##..", "...####", "#####..",
                                          "#####..", "...####", "...##.."};
  if (state == BatteryState::Charging || state == BatteryState::SwitchedOff) {
    const bool charging = state == BatteryState::Charging;
    const char* const* glyph = charging ? kBolt : kPlug;
    constexpr int kGlyphW = 7;
    constexpr int kGlyphH = 6;
    const int glyphX = bodyX + (kBodyW - kGlyphW) / 2;
    const int glyphY = bodyY + 1;
    for (int y = 0; y < kGlyphH; ++y) {
      for (int x = 0; x < kGlyphW; ++x) {
        if (glyph[y][x] == '#') canvas.pixel(glyphX + x, glyphY + y, charging ? kWarn : kInfo);
      }
    }
    return right - bodyX;
  }

  percent = std::min(100, std::max(0, percent));
  // At least a sliver while there's any charge, so a low battery doesn't look empty.
  const int inner = kBodyW - 4;
  const int fill = percent > 0 ? std::max(1, (inner * percent + 50) / 100) : 0;
  canvas.fillRect(bodyX + 2, bodyY + 2, fill, kBodyH - 4, batteryColor(percent));

  char text[6];
  std::snprintf(text, sizeof(text), "%d%%", percent);
  const int textW = Canvas::textWidth(text, Font::Small);
  const int textX = bodyX - 3 - textW;
  canvas.text({textX, centerY - 4, textW, 9}, text, percent < 15 ? kBad : kText, Font::Small,
              Align::Left);
  return right - textX;
}

void drawBar(Canvas& canvas, const Rect& r, float fraction, uint8_t fill, uint8_t track) {
  fraction = std::min(1.0f, std::max(0.0f, fraction));
  canvas.fillRect(r, track);
  const int w = static_cast<int>(static_cast<float>(r.w) * fraction + 0.5f);
  canvas.fillRect(r.x, r.y, w, r.h, fill);
}

void drawPanel(Canvas& canvas, const Rect& r, const char* title, uint8_t titleColor) {
  canvas.fillRect(r, kPanel);
  canvas.rect(r, kLine);
  if (title && *title) {
    canvas.fillRect(r.x + 1, r.y + 1, r.w - 2, 12, kPanelHi);
    canvas.text({r.x + 5, r.y + 1, r.w - 10, 12}, title, titleColor, Font::Small, Align::Left);
  }
}

void drawList(Canvas& canvas, const Rect& area, const ListRow* rows, int count, int selected,
              int& scroll) {
  const int visible = std::max(1, area.h / kListRowHeight);
  if (selected < scroll) scroll = selected;
  if (selected >= scroll + visible) scroll = selected - visible + 1;
  // Info rows after the last selectable one can't be reached by moving, so show them
  // once the selection gets there.
  bool onlyInfoAfter = true;
  for (int i = selected + 1; i < count; ++i) onlyInfoAfter &= rows[i].info;
  if (onlyInfoAfter) scroll = std::max(scroll, std::min(selected, count - visible));
  scroll = std::max(0, std::min(scroll, std::max(0, count - visible)));

  // Room on the right for the scroll mark when the list doesn't fit.
  const bool scrolls = count > visible;
  const Rect rowsArea{area.x, area.y, area.w - (scrolls ? 5 : 0), area.h};
  canvas.setClip(area);
  const int labelWidth = rowsArea.w * 45 / 100;
  for (int i = scroll; i < count && i < scroll + visible; ++i) {
    const ListRow& row = rows[i];
    const int y = rowsArea.y + (i - scroll) * kListRowHeight;
    const bool isSelected = i == selected && !row.info;
    if (isSelected) {
      canvas.fillRect(rowsArea.x, y, rowsArea.w, kListRowHeight - 1, kPanelHi);
      canvas.fillRect(rowsArea.x, y, 2, kListRowHeight - 1, kAccent);
    }
    // A short value leaves the label more room, so long names aren't cut for nothing.
    int extra = row.opens ? 10 : 0;
    if (row.bar >= 0.0f) extra += 50;
    const int valueWidth = row.value[0] ? Canvas::textWidth(row.value, Font::Small) + 8 : 0;
    const int roomy = std::max(labelWidth, rowsArea.w - 4 - extra - valueWidth);
    const Rect label{rowsArea.x + 6, y, roomy - 6, kListRowHeight - 1};
    canvas.text(label, row.label, row.info ? kTextDim : (isSelected ? kWhite : kText),
                Font::Small, Align::Left);

    int valueRight = rowsArea.right() - 4;
    if (row.opens) {
      canvas.text({valueRight - 5, y, 5, kListRowHeight - 1}, ">",
                  isSelected ? kAccent : kTextDim, Font::Small, Align::Right);
      valueRight -= 10;
    }
    const int valueLeft = rowsArea.x + labelWidth;
    if (row.bar >= 0.0f) {
      const int barWidth = 44;
      drawBar(canvas, {valueRight - barWidth, y + 4, barWidth, 4}, row.bar,
              isSelected ? kAccent : kTextDim, kLine);
      valueRight -= barWidth + 6;
    }
    canvas.text({valueLeft, y, valueRight - valueLeft, kListRowHeight - 1}, row.value,
                row.valueColor, Font::Small, Align::Right);
  }
  canvas.clearClip();

  if (scrolls) {
    const int trackH = visible * kListRowHeight - 2;
    const int thumbH = std::max(6, trackH * visible / count);
    const int thumbY = area.y + (trackH - thumbH) * scroll / std::max(1, count - visible);
    canvas.vline(area.right() - 1, area.y, trackH, kPanelHi);
    canvas.fillRect(area.right() - 2, thumbY, 2, thumbH, kTextDim);
  }
}

int firstSelectable(const ListRow* rows, int count, int from) {
  for (int i = std::max(0, from); i < count; ++i) {
    if (!rows[i].info) return i;
  }
  return 0;
}

bool moveSelection(const KeyAction& key, const ListRow* rows, int count, int& selected) {
  int step = 0;
  if (key.action == Action::Up) step = -1;
  if (key.action == Action::Down) step = 1;
  if (step == 0) return false;
  for (int i = selected + step; i >= 0 && i < count; i += step) {
    if (!rows[i].info) {
      selected = i;
      break;
    }
  }
  return true;
}

}  // namespace ui
