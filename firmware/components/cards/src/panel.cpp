#include "cards/panel.h"

#include <cstdio>
#include <cstring>
#include <new>

namespace cards {

namespace {

struct Name {
  const char* key;
  const char* name;
};

// In the order they are on the panel, top to bottom, left to right.
const Name kKnobs[] = {{"main", "Main"}, {"x", "Knob X"}, {"y", "Knob Y"}, {"z", "Switch"}};
const Name kInputs[] = {{"audio_l", "Audio In 1"}, {"audio_r", "Audio In 2"},
                        {"cv_1", "CV In 1"},       {"cv_2", "CV In 2"},
                        {"pulse_1", "Pulse In 1"}, {"pulse_2", "Pulse In 2"}};
const Name kOutputs[] = {{"audio_out_l", "Audio Out 1"}, {"audio_out_r", "Audio Out 2"},
                         {"cv_out_1", "CV Out 1"},       {"cv_out_2", "CV Out 2"},
                         {"pulse_out_1", "Pulse Out 1"}, {"pulse_out_2", "Pulse Out 2"}};
const Name kLeds[] = {{"LED0", "LED 0"}, {"LED1", "LED 1"}, {"LED2", "LED 2"},
                      {"LED3", "LED 3"}, {"LED4", "LED 4"}, {"LED5", "LED 5"}};
const char* const kPositions[] = {"up", "middle", "down", "tap"};

template <int N>
int find(const Name (&table)[N], const char* key) {
  for (int i = 0; i < N; ++i) {
    if (std::strcmp(table[i].key, key) == 0) return i;
  }
  return -1;
}

// Where an item goes on the page: by section, then by its place on the panel. Ones the
// panel doesn't have a place for go after the rest of their section.
int rank(const PanelItem& item) {
  int section;
  int place;
  switch (item.section) {
    case 'c': section = 0, place = find(kKnobs, item.key); break;
    case 'i': section = 1, place = find(kInputs, item.key); break;
    case 'o': section = 2, place = find(kOutputs, item.key); break;
    case 'l': section = 3, place = find(kLeds, item.key); break;
    default: section = 4, place = -1; break;
  }
  return section * 100 + (place < 0 ? 99 : place);
}

int positionRank(const char* position) {
  for (int i = 0; i < 4; ++i) {
    if (std::strcmp(kPositions[i], position) == 0) return i;
  }
  return 4;
}

// Splits `line` at tabs, in place. Returns how many fields; `fields` holds up to `max`.
int split(char* line, char** fields, int max) {
  int count = 0;
  char* p = line;
  for (;;) {
    if (count < max) fields[count] = p;
    ++count;
    char* tab = std::strchr(p, '\t');
    if (!tab) break;
    *tab = '\0';
    p = tab + 1;
  }
  return count;
}

bool parseInt(const char* text, int& value) {
  if (!*text) return false;
  int v = 0;
  for (const char* p = text; *p; ++p) {
    if (*p < '0' || *p > '9' || v > 100000) return false;
    v = v * 10 + (*p - '0');
  }
  value = v;
  return true;
}

}  // namespace

const char* panelItemName(char section, const char* key) {
  int i;
  switch (section) {
    case 'c': i = find(kKnobs, key); return i >= 0 ? kKnobs[i].name : key;
    case 'i': i = find(kInputs, key); return i >= 0 ? kInputs[i].name : key;
    case 'o': i = find(kOutputs, key); return i >= 0 ? kOutputs[i].name : key;
    case 'l': i = find(kLeds, key); return i >= 0 ? kLeds[i].name : key;
    default: return key;
  }
}

void CardPanel::clear() {
  text_.reset();
  items_.reset();
  itemCount_ = 0;
  viewCount_ = 0;
  defaultView_ = 0;
  switchCount_ = 0;
}

bool CardPanel::read(const char* panelsPath, const CardDetail& card) {
  clear();
  if (!card.hasPanel() || card.panelLength > kMaxBytes) return false;
  std::FILE* file = std::fopen(panelsPath, "rb");
  if (!file) return false;
  std::unique_ptr<char[]> text(new (std::nothrow) char[card.panelLength + 1]);
  bool good = text && std::fseek(file, static_cast<long>(card.panelOffset), SEEK_SET) == 0 &&
              std::fread(text.get(), 1, card.panelLength, file) == card.panelLength;
  std::fclose(file);
  return good && parse(text.get(), card.panelLength, card.id);
}

bool CardPanel::parse(const char* source, uint32_t length, const char* cardId) {
  clear();
  if (length == 0 || length > kMaxBytes || !cardId) return false;
  text_.reset(new (std::nothrow) char[length + 1]);
  if (!text_) return false;
  std::memcpy(text_.get(), source, length);
  char* text = text_.get();
  text[length] = '\0';

  // The block ends with its card's N line.
  if (text[length - 1] != '\n') {
    clear();
    return false;
  }
  text[length - 1] = '\0';
  char* last = std::strrchr(text, '\n');
  last = last ? last + 1 : text;
  if (std::strncmp(last, "N\t", 2) != 0 || std::strcmp(last + 2, cardId) != 0) {
    clear();
    return false;
  }

  int lines = 1;
  for (const char* p = text; *p; ++p) lines += *p == '\n';
  items_.reset(new (std::nothrow) PanelItem[lines]);
  if (!items_) {
    clear();
    return false;
  }

  const char* defaultId = "";
  char* line = text;
  while (line) {
    char* next = std::strchr(line, '\n');
    if (next) *next++ = '\0';
    char* f[8];
    const int n = split(line, f, 8);
    if (line[0] == 'K' && line[1] == '\0' && n == 7) {
      PanelItem& item = items_[itemCount_];
      int view = -1;
      if (std::strcmp(f[1], "-") == 0 || parseInt(f[1], view)) {
        item.view = static_cast<int16_t>(view);
        item.section = f[2][0];
        item.key = f[3];
        item.type = f[4];
        item.label = f[5];
        item.description = f[6];
        if (item.key[0]) ++itemCount_;
      }
    } else if (line[0] == 'V' && line[1] == '\0' && n == 4 && viewCount_ < kMaxViews) {
      View& view = views_[viewCount_];
      if (parseInt(f[1], view.number)) {
        view.id = f[2];
        view.name = f[3][0] ? f[3] : f[2];
        ++viewCount_;
      }
    } else if (line[0] == 'W' && line[1] == '\0' && n == 2) {
      defaultId = f[1];
    } else if (line[0] == 'S' && line[1] == '\0' && n == 3 && switchCount_ < kMaxSwitch) {
      switch_[switchCount_].position = f[1];
      switch_[switchCount_].text = f[2];
      ++switchCount_;
    }
    // N, and anything a later version writes, is passed over.
    line = next;
  }

  // Views in their own order, the switch in up, middle, down, tap.
  for (int i = 1; i < viewCount_; ++i) {
    for (int j = i; j > 0 && views_[j - 1].number > views_[j].number; --j) {
      const View t = views_[j];
      views_[j] = views_[j - 1];
      views_[j - 1] = t;
    }
  }
  for (int i = 1; i < switchCount_; ++i) {
    for (int j = i; j > 0 && positionRank(switch_[j - 1].position) >
                                 positionRank(switch_[j].position); --j) {
      const Switch t = switch_[j];
      switch_[j] = switch_[j - 1];
      switch_[j - 1] = t;
    }
  }
  for (int i = 0; i < viewCount_; ++i) {
    if (std::strcmp(views_[i].id, defaultId) == 0) defaultView_ = i;
  }
  return true;
}

const char* CardPanel::viewName(int view) const {
  if (viewCount_ == 0 || view < 0 || view >= viewCount_) return "Panel";
  return views_[view].name;
}

int CardPanel::items(int view, const PanelItem** out, int max) const {
  if (!loaded() || !out || max <= 0) return 0;
  const int number = viewCount_ > 0 && view >= 0 && view < viewCount_ ? views_[view].number : -2;
  auto same = [](const PanelItem& a, const PanelItem& b) {
    return a.section == b.section && std::strcmp(a.key, b.key) == 0;
  };
  int count = 0;
  // The panel as it always is, with the view's own in place of any it has.
  for (int i = 0; i < itemCount_ && count < max; ++i) {
    const PanelItem& base = items_[i];
    if (base.view != -1) continue;
    const PanelItem* chosen = &base;
    for (int k = 0; k < itemCount_; ++k) {
      if (items_[k].view == number && same(items_[k], base)) chosen = &items_[k];
    }
    out[count++] = chosen;
  }
  // Then the view's that the panel doesn't always have.
  for (int i = 0; i < itemCount_ && count < max; ++i) {
    const PanelItem& own = items_[i];
    if (own.view != number) continue;
    bool replaced = false;
    for (int k = 0; k < itemCount_ && !replaced; ++k) {
      replaced = items_[k].view == -1 && same(items_[k], own);
    }
    bool twice = false;
    for (int k = 0; k < count && !twice; ++k) twice = same(*out[k], own);
    if (!replaced && !twice) out[count++] = &own;
  }
  for (int i = 1; i < count; ++i) {
    for (int j = i; j > 0 && rank(*out[j - 1]) > rank(*out[j]); --j) {
      const PanelItem* t = out[j];
      out[j] = out[j - 1];
      out[j - 1] = t;
    }
  }
  return count;
}

}  // namespace cards
