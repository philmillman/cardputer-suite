#include "cards/screens.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

#include "cards/net_screens.h"
#include "cards/scores.h"
#include "screen_util.h"
#include "ui/app.h"
#include "ui/screens.h"
#include "ui/settings.h"
#include "ui/theme.h"

namespace cards {
namespace {

using ui::Align;
using ui::Canvas;
using ui::Font;
using ui::Rect;

using detail::centered;
using detail::clampInt;
using detail::copyText;
using detail::headline;
using detail::kLineStep;
using detail::kParagraphGap;
using detail::line;
using detail::scrollMark;
constexpr int kConfirmWrite = 1;
constexpr int kConfirmFetch = 1;
constexpr int kConfirmRestart = 1;
constexpr int kConfirmFlasher = 1;
constexpr int kConfirmSwitch = 2;
constexpr int kConfirmSaveNote = 1;

// The text in lines of at most `area.w` pixels, broken at spaces.
int wrap(Canvas& canvas, const Rect& area, const char* text, uint8_t color, bool center) {
  const int charW = Canvas::charWidth(Font::Small);
  const int maxChars = clampInt((area.w + 1) / charW, 1, 47);
  const int height = Canvas::lineHeight(Font::Small);
  int y = area.y;
  const char* p = text;
  while (*p) {
    while (*p == ' ') ++p;
    if (!*p) break;
    if (y + height > area.bottom()) break;
    const int remaining = static_cast<int>(std::strlen(p));
    int length = remaining;
    int next = remaining;
    if (remaining > maxChars) {
      // The last space that leaves the line no longer than the width, else break mid-word.
      int cut = maxChars;
      while (cut > 0 && p[cut] != ' ') --cut;
      if (cut == 0) cut = maxChars;
      length = cut;
      next = cut;
    }
    while (length > 0 && p[length - 1] == ' ') --length;
    char line[48];
    std::snprintf(line, sizeof(line), "%.*s", length, p);
    if (center) {
      canvas.text({area.x, y, area.w, height}, line, color, Font::Small, Align::Center);
    } else {
      canvas.text(area.x, y, line, color, Font::Small);
    }
    y += kLineStep;
    p += next;
  }
  return y;
}

// The steps that put a Computer in its boot ROM, numbered. Returns the y under them.
int drawSteps(Canvas& canvas, int y) {
  static constexpr const char* kSteps[] = {
      "Take the card out of the Computer",
      "Tap the Computer's reset button",
      "Plug the Computer into the Cardputer",
  };
  for (int i = 0; i < 3; ++i) {
    char number[2] = {static_cast<char>('1' + i), '\0'};
    canvas.text(ui::kMargin, y, number, ui::kAccent, Font::Small);
    line(canvas, ui::kMargin + 10, y, kSteps[i], ui::kText);
    y += 12;
  }
  return y;
}

// The names on the screen are ASCII only.
void cleanName(char* text) {
  for (char* c = text; *c; ++c) {
    if (*c < 0x20 || *c > 0x7E) *c = '?';
  }
}

// "name.uf2" -> "name".
void withoutExtension(const char* fileName, char* out, size_t size) {
  copyText(out, size, fileName);
  const size_t n = std::strlen(out);
  if (n > 4 && out[n - 4] == '.' && (out[n - 3] | 0x20) == 'u' && (out[n - 2] | 0x20) == 'f' &&
      out[n - 1] == '2') {
    out[n - 4] = '\0';
  }
  cleanName(out);
}

// A star 7 pixels across, for scores.
constexpr int kStarSize = 7;
void drawStar(Canvas& canvas, int x, int y, uint8_t color) {
  static constexpr const char* kStar[kStarSize] = {
      "   #   ",
      "  ###  ",
      "#######",
      " ##### ",
      "  ###  ",
      " ## ## ",
      " #   # ",
  };
  for (int row = 0; row < kStarSize; ++row) {
    for (int col = 0; col < kStarSize; ++col) {
      if (kStar[row][col] == '#') canvas.pixel(x + col, y + row, color);
    }
  }
}

// "3 stars", "1 star", "Not rated".
void starsText(int stars, char* out, size_t size) {
  if (stars <= 0) {
    copyText(out, size, "Not rated");
  } else {
    std::snprintf(out, size, "%d star%s", stars, stars == 1 ? "" : "s");
  }
}

int directionOf(const ui::KeyAction& key) {
  switch (key.action) {
    case ui::Action::Inc:
    case ui::Action::Right: return 1;
    case ui::Action::Dec:
    case ui::Action::Left: return -1;
    default: return 0;
  }
}

// Walks `text` a line at a time: lines of at most `maxChars` characters, broken at spaces
// (or inside a word that is too long), and at every '\n'. Starts at `p`; on true, the line
// is [start, start + length) and `p` is where the next one begins. Nothing is copied.
bool nextLine(const char*& p, int maxChars, const char*& start, int& length) {
  if (!p || *p == '\0') return false;
  const char* end = p;
  while (*end && *end != '\n') ++end;
  start = p;
  int n = static_cast<int>(end - p);
  if (n <= maxChars) {
    length = n;
    p = *end == '\n' ? end + 1 : end;
  } else {
    int cut = maxChars;
    while (cut > 0 && p[cut] != ' ') --cut;
    if (cut == 0) cut = maxChars;
    length = cut;
    p += cut;
    while (*p == ' ') ++p;
  }
  while (length > 0 && start[length - 1] == ' ') --length;
  return true;
}

int countLines(const char* text, int maxChars) {
  int n = 0;
  const char* start;
  int length;
  while (nextLine(text, maxChars, start, length)) ++n;
  return n;
}

constexpr int kHintHeight = 10;

}  // namespace

int drawWrapped(ui::Canvas& canvas, const ui::Rect& area, const char* text, uint8_t color) {
  return wrap(canvas, area, text, color, false);
}

void formatBytes(uint32_t bytes, char* out, int size) {
  const size_t n = static_cast<size_t>(size);
  if (bytes < 1024) {
    std::snprintf(out, n, "%uB", static_cast<unsigned>(bytes));
    return;
  }
  const uint32_t kb = (bytes + 512) / 1024;
  if (kb < 1000) {
    std::snprintf(out, n, "%uK", static_cast<unsigned>(kb));
    return;
  }
  // In tenths of a megabyte, rounded.
  const uint64_t tenths = (static_cast<uint64_t>(bytes) * 10 + 524288) / 1048576;
  if (tenths < 100) {
    std::snprintf(out, n, "%u.%uM", static_cast<unsigned>(tenths / 10),
                  static_cast<unsigned>(tenths % 10));
  } else {
    std::snprintf(out, n, "%uM", static_cast<unsigned>((tenths + 5) / 10));
  }
}

// ---- Write ----

void WriteScreen::begin(const WriteSource& source, const char* name, uint32_t bytes,
                        bool bigCard) {
  source_ = source;
  bigCard_ = bigCard;
  copyText(name_, sizeof(name_), name);
  bytes_ = bytes;
  step_ = model_.link().link == Link::BootRom ? Step::Insert : Step::Connect;
  job_ = JobStatus{};
}

bool WriteScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  switch (step_) {
    case Step::Working:
      // Nothing may leave the screen while a card is half written.
      return true;
    case Step::Connect:
      return false;
    case Step::Insert:
      if (key.action == ui::Action::Enter) {
        app.confirm("Erase the card and write this?", this, kConfirmWrite);
        return true;
      }
      return false;
    case Step::Done:
      if (key.action == ui::Action::Enter) {
        app.pop();
        return true;
      }
      return false;
    case Step::Failed:
      if (key.action == ui::Action::Enter) {
        step_ = model_.link().link == Link::BootRom ? Step::Insert : Step::Connect;
        return true;
      }
      return false;
  }
  return false;
}

void WriteScreen::tick(uint32_t nowMs, ui::App& app) {
  (void)nowMs;
  (void)app;
  const bool ready = model_.link().link == Link::BootRom;
  switch (step_) {
    case Step::Connect:
      if (ready) step_ = Step::Insert;
      break;
    case Step::Insert:
      if (!ready) step_ = Step::Connect;
      break;
    case Step::Working:
      job_ = model_.job();
      if (!job_.running) step_ = job_.result.ok() ? Step::Done : Step::Failed;
      break;
    // The Computer leaves the bus when it restarts, so these don't follow the link.
    case Step::Done:
    case Step::Failed:
      break;
  }
}

void WriteScreen::onConfirm(int id, ui::App& app) {
  if (id != kConfirmWrite) return;
  if (model_.startWrite(source_)) {
    job_ = model_.job();
    step_ = Step::Working;
  } else {
    app.toast("Busy, try again");
  }
}

void WriteScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  switch (step_) {
    case Step::Connect: drawConnect(canvas, body, app); break;
    case Step::Insert: drawInsert(canvas, body); break;
    case Step::Working: drawWorking(canvas, body); break;
    case Step::Done: drawDone(canvas, body); break;
    case Step::Failed: drawFailed(canvas, body); break;
  }
}

void WriteScreen::drawConnect(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  char title[48];
  std::snprintf(title, sizeof(title), "Write: %s", name_);
  line(canvas, ui::kMargin, body.y + 4, title, ui::kAccent);
  int y = drawSteps(canvas, body.y + 20);

  y += 6;
  const LinkStatus link = model_.link();
  if (link.link == Link::Other) {
    // Forty characters, a little too long for one line.
    drawWrapped(canvas, {ui::kMargin, y, body.w - 2 * ui::kMargin, 20},
                "That isn't a Computer waiting for a card", ui::kWarn);
  } else {
    // One to three dots, a step every 400 ms, so it's clear the screen hasn't frozen.
    const int dots = 1 + static_cast<int>((app.now() / 400) % 3);
    char status[40];
    std::snprintf(status, sizeof(status), "Waiting for the Computer%.*s", dots, "...");
    line(canvas, ui::kMargin, y, status, ui::kText);
  }
  const Rect rest{ui::kMargin, body.bottom() - 24, body.w - 2 * ui::kMargin, 20};
  drawWrapped(canvas, rest, "Nothing? Power the Workshop System off and on", ui::kTextDim);
}

void WriteScreen::drawInsert(ui::Canvas& canvas, const ui::Rect& body) {
  int y = headline(canvas, body.y + 4, "Computer found", ui::kGood);
  line(canvas, ui::kMargin, y + 4, "Put the card in the slot now.", ui::kText);
  line(canvas, ui::kMargin, y + 16, "Don't press reset.", ui::kText);
  int infoY = y + 36;
  if (bigCard_) {
    line(canvas, ui::kMargin, y + 28, "This firmware needs a 16MB card", ui::kWarn);
    infoY += 8;
  }
  char size[8];
  formatBytes(bytes_, size, sizeof(size));
  char info[56];
  std::snprintf(info, sizeof(info), "%s  %s", name_, size);
  line(canvas, ui::kMargin, infoY, info, ui::kTextDim);
  line(canvas, ui::kMargin, body.bottom() - 12, "Enter: write   `: cancel", ui::kTextDim);
}

void WriteScreen::drawWorking(ui::Canvas& canvas, const ui::Rect& body) {
  // Drawn over the page beneath, so it covers all of the body.
  canvas.fillRect(body, ui::kBg);
  const char* phase = "Writing";
  bool bar = true;
  switch (job_.phase) {
    case WritePhase::Checking:
      phase = "Checking the file";
      bar = false;
      break;
    case WritePhase::Writing: phase = "Writing"; break;
    case WritePhase::Verifying: phase = "Checking the card"; break;
    case WritePhase::Restarting:
      phase = "Restarting the Computer";
      bar = false;
      break;
    default: bar = false; break;
  }
  int y = headline(canvas, body.y + 4, phase, ui::kText);
  y += 4;
  if (bar) {
    const int percent = job_.total > 0
                            ? static_cast<int>(std::min<uint64_t>(
                                  100, static_cast<uint64_t>(job_.done) * 100 / job_.total))
                            : 0;
    const Rect track{ui::kMargin, y, 190, 8};
    ui::drawBar(canvas, track, static_cast<float>(percent) / 100.0f, ui::kAccent, ui::kLine);
    char text[8];
    std::snprintf(text, sizeof(text), "%d%%", percent);
    canvas.text(track.right() + 8, y, text, ui::kText, Font::Small);
  }
  line(canvas, ui::kMargin, y + 18, name_, ui::kTextDim);
  const Rect warn{ui::kMargin, body.bottom() - 24, body.w - 2 * ui::kMargin, 20};
  drawWrapped(canvas, warn, "Keep the Computer plugged in and powered", ui::kWarn);
}

void WriteScreen::drawDone(ui::Canvas& canvas, const ui::Rect& body) {
  int y = headline(canvas, body.y + 4, "Written and checked", ui::kGood);
  line(canvas, ui::kMargin, y + 2, name_, ui::kText);
  // The card is right either way; this is only about whether the Computer was told.
  line(canvas, ui::kMargin, y + 20,
       job_.result.restarted ? "The Computer has restarted into it."
                             : "Tap the Computer's reset to start it.",
       ui::kText);
  line(canvas, ui::kMargin, y + 32, "You can unplug the cable now.", ui::kText);
  line(canvas, ui::kMargin, body.bottom() - 12, "Enter: done", ui::kTextDim);
}

void WriteScreen::drawFailed(ui::Canvas& canvas, const ui::Rect& body) {
  const WriteResult& r = job_.result;
  const int width = body.w - 2 * ui::kMargin;
  int y = headline(canvas, body.y + 4, writeErrorText(r.error), ui::kBad);
  auto paragraph = [&](const char* text, uint8_t color = ui::kText) {
    y = drawWrapped(canvas, {ui::kMargin, y, width, body.bottom() - 16 - y}, text, color) +
        kParagraphGap;
  };
  constexpr const char* kAgain = "The card needs writing again before it will work.";
  char text[80];
  switch (r.error) {
    case WriteError::File:
      paragraph(uf2ErrorText(r.fileError));
      if (r.cardTouched) {
        // The SD card stopped reading after the write had begun.
        paragraph("Check the SD card is pushed in.");
        paragraph(kAgain);
      } else {
        paragraph("Nothing was written. Get the file again, or try another.");
      }
      break;
    case WriteError::NoCard:
      paragraph("Nothing in the slot answered. Start again from step 1, and put the card in "
                "when asked.");
      break;
    case WriteError::TooSmall:
      std::snprintf(text, sizeof(text), "This firmware needs a bigger card than the %uMB one in "
                    "the slot.", static_cast<unsigned>(r.cardBytes >> 20));
      paragraph(text);
      paragraph(kAgain);
      break;
    case WriteError::Link:
      paragraph("Check the card is in and the cable is firm, then start again.");
      if (r.cardTouched) paragraph(kAgain);
      std::snprintf(text, sizeof(text), "%s at %08lX", picoboot::statusText(r.deviceStatus),
                    static_cast<unsigned long>(r.address));
      paragraph(text, ui::kTextDim);
      break;
    case WriteError::Mismatch:
      paragraph("The card didn't keep what was written. Push it in firmly and try again; if "
                "it keeps happening the card may be worn out.");
      std::snprintf(text, sizeof(text), "differs at %08lX", static_cast<unsigned long>(r.address));
      paragraph(text, ui::kTextDim);
      break;
    case WriteError::None: break;
  }
  line(canvas, ui::kMargin, body.bottom() - 12, "Enter: try again   `: leave", ui::kTextDim);
}

// ---- About ----

namespace {
constexpr int kAboutChars = 37;  // 226 px: the body less its margins and the scroll mark
constexpr int kAboutTop = 14;    // under the heading, from the top of the body
}  // namespace

void AboutScreen::begin(const char* title, const char* text) {
  heading_ = title ? title : "";
  text_ = text ? text : "";
  scroll_ = 0;
  lineCount_ = countLines(text_, kAboutChars);
}

bool AboutScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  (void)app;
  const int last = std::max(0, lineCount_ - visible_);
  switch (key.action) {
    case ui::Action::Up: scroll_ -= 1; break;
    case ui::Action::Down: scroll_ += 1; break;
    case ui::Action::Left: scroll_ -= visible_; break;
    case ui::Action::Right: scroll_ += visible_; break;
    default: return false;
  }
  scroll_ = clampInt(scroll_, 0, last);
  return true;
}

void AboutScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  canvas.text(ui::kMargin, body.y + 3, heading_, ui::kAccent, Font::Small,
              body.w - 2 * ui::kMargin);
  const int top = body.y + kAboutTop + 3;
  const int bottom = body.bottom() - 2;
  visible_ = std::max(1, (bottom - top) / kLineStep);
  scroll_ = clampInt(scroll_, 0, std::max(0, lineCount_ - visible_));

  const char* p = text_;
  const char* start;
  int length;
  int index = 0;
  while (nextLine(p, kAboutChars, start, length)) {
    if (index >= scroll_ + visible_) break;
    if (index >= scroll_ && length > 0) {
      char buffer[kAboutChars + 1];
      std::snprintf(buffer, sizeof(buffer), "%.*s", length, start);
      canvas.text(ui::kMargin, top + (index - scroll_) * kLineStep, buffer, ui::kText,
                  Font::Small);
    }
    ++index;
  }
  if (lineCount_ > visible_) {
    scrollMark(canvas, {body.x, top, body.w - 3, visible_ * kLineStep}, visible_, kLineStep,
               lineCount_, scroll_);
  }
}

// ---- Panel ----

namespace {

constexpr int kPanelChars = kAboutChars;
constexpr int kDetailIndent = 2;  // characters
// As much README text as is kept for the screen.
constexpr int kReadmeTextBytes = 12 * 1024;

// The text the page is built from is lines, each starting with its style's byte.
char styleByte(PanelScreen::Style style) { return static_cast<char>(1 + static_cast<int>(style)); }

struct Builder {
  char* out;
  int n = 0;
  void add(const char* text) {
    const int length = static_cast<int>(std::strlen(text));
    if (out) std::memcpy(out + n, text, static_cast<size_t>(length));
    n += length;
  }
  void start(PanelScreen::Style style) {
    if (out) out[n] = styleByte(style);
    ++n;
  }
  void end() {
    if (out) out[n] = '\n';
    ++n;
  }
  void lineOf(PanelScreen::Style style, const char* a, const char* b = "", const char* c = "",
              const char* d = "") {
    start(style);
    add(a);
    add(b);
    add(c);
    add(d);
    end();
  }
};

// True when `heading` names the card: its title or its id, letters and digits alone, any
// case. A README often starts with one, which the page already shows above it.
bool namesCard(const char* heading, const CardDetail& card) {
  auto same = [](const char* a, const char* b) {
    for (;;) {
      while (*a && !std::isalnum(static_cast<unsigned char>(*a))) ++a;
      while (*b && !std::isalnum(static_cast<unsigned char>(*b))) ++b;
      if (!*a || !*b) return !*a && !*b;
      if (std::tolower(static_cast<unsigned char>(*a)) !=
          std::tolower(static_cast<unsigned char>(*b))) {
        return false;
      }
      ++a;
      ++b;
    }
  };
  return same(heading, card.title) || same(heading, card.id);
}

// " (as CV)" for a jack used as something its name doesn't say, else "".
const char* usedAs(const char* name, const char* type) {
  struct As {
    const char* type;
    const char* name;
    const char* text;
  };
  static const As kAs[] = {{"audio", "Audio", " (as audio)"},
                           {"cv", "CV", " (as CV)"},
                           {"pulse", "Pulse", " (as pulse)"}};
  for (const As& as : kAs) {
    if (std::strcmp(type, as.type) == 0) {
      return std::strncmp(name, as.name, std::strlen(as.name)) == 0 ? "" : as.text;
    }
  }
  return "";
}

}  // namespace

void PanelScreen::begin(int index, const CardDetail& card) {
  release();
  index_ = index;
  card_ = &card;
  view_ = -1;
  scroll_ = 0;
}

void PanelScreen::release() {
  text_.reset();
  lines_.reset();
  panel_.clear();
  lineCount_ = 0;
  tried_ = false;
  missing_ = false;
}

void PanelScreen::onHide(ui::App& app) {
  (void)app;
  release();  // read again if it comes back
}

int PanelScreen::build(char* out) const {
  Builder b{out};
  const PanelItem* items[64];
  const int count = panel_.items(view(), items, 64);
  struct Section {
    const char* heading;
    char section;
  };
  static const Section kSections[] = {
      {"KNOBS", 'c'}, {"SWITCH", 's'}, {"INPUTS", 'i'}, {"OUTPUTS", 'o'}, {"LEDS", 'l'}};
  auto inSection = [](const PanelItem& item, char section) {
    if (section == 's') return item.section == 'c' && std::strcmp(item.key, "z") == 0;
    if (section == 'c') return item.section == 'c' && std::strcmp(item.key, "z") != 0;
    return item.section == section;
  };
  bool first = true;
  auto heading = [&](const char* text) {
    if (!first) b.lineOf(Style::Body, "");
    first = false;
    b.lineOf(Style::Heading, text);
  };
  for (const Section& section : kSections) {
    bool any = section.section == 's' && panel_.switchCount() > 0;
    for (int i = 0; i < count && !any; ++i) any = inSection(*items[i], section.section);
    if (!any) continue;
    heading(section.heading);
    bool switchItem = false;
    for (int i = 0; i < count; ++i) {
      const PanelItem& item = *items[i];
      if (!inSection(item, section.section)) continue;
      const char* name = panelItemName(item.section, item.key);
      const bool jack = item.section == 'i' || item.section == 'o';
      b.lineOf(Style::Item, name, item.label[0] ? ": " : "", item.label,
               jack ? usedAs(name, item.type) : "");
      if (item.description[0]) b.lineOf(Style::Detail, item.description);
      switchItem = switchItem || section.section == 's';
    }
    if (section.section == 's') {
      if (!switchItem) b.lineOf(Style::Item, "Switch");
      for (int i = 0; i < panel_.switchCount(); ++i) {
        char position[12];
        copyText(position, sizeof(position), panel_.switchPosition(i));
        position[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(position[0])));
        b.lineOf(Style::Detail, position, ": ", panel_.switchText(i));
      }
    }
  }
  if (out) out[b.n] = '\0';
  return b.n + 1;
}

bool PanelScreen::load() {
  tried_ = true;
  changes_ = net_ ? net_->firmwareChanges() : 0;
  if (!card_) return false;
  if (readme()) {
    std::unique_ptr<char[]> text(new (std::nothrow) char[kReadmeTextBytes]);
    if (!text) return false;
    if (!model_.readmeText(*card_, text.get(), kReadmeTextBytes)) {
      missing_ = true;
      return false;
    }
    // Without a first heading that only names the card, and the blank line under it.
    const char* from = text.get();
    if (from[0] == '#' && from[1] == ' ') {
      const char* end = std::strchr(from, '\n');
      const std::string heading(from + 2, end ? static_cast<size_t>(end - from - 2)
                                              : std::strlen(from + 2));
      if (namesCard(heading.c_str(), *card_)) {
        from = end ? end + 1 : from + std::strlen(from);
        while (*from == '\n') ++from;
      }
    }
    // Kept at the size it came to.
    const size_t length = std::strlen(from);
    text_.reset(new (std::nothrow) char[length + 1]);
    if (!text_) return false;
    std::memcpy(text_.get(), from, length + 1);
  } else {
    if (!model_.cardPanel(*card_, panel_)) return false;
    if (view_ < 0) view_ = panel_.defaultView();
    view_ = clampInt(view_, 0, panel_.viewCount() - 1);
    const int size = build(nullptr);
    text_.reset(new (std::nothrow) char[static_cast<size_t>(size)]);
    if (!text_) {
      panel_.clear();
      return false;
    }
    build(text_.get());
  }

  // Wrapped to the screen, a line at a time; counted first, then noted.
  for (int pass = 0; pass < 2; ++pass) {
    int n = 0;
    const char* p = text_.get();
    while (*p) {
      const char* end = std::strchr(p, '\n');
      if (!end) end = p + std::strlen(p);
      Style style = Style::Body;
      if (*p >= 1 && *p <= 4) {
        style = static_cast<Style>(*p - 1);
        ++p;
      } else if (p[0] == '#' && p[1] == ' ') {
        style = Style::Heading;  // a README's heading
        p += 2;
      }
      const int width = style == Style::Detail ? kPanelChars - kDetailIndent : kPanelChars;
      auto note = [&](const char* start, int length) {
        if (lines_) {
          Line& line = lines_[n];
          line.start = static_cast<uint16_t>(start - text_.get());
          line.length = static_cast<uint8_t>(length);
          line.style = style;
        }
        ++n;
      };
      if (p == end) note(p, 0);  // a blank line
      while (p < end) {
        const char* start;
        int length;
        if (!nextLine(p, width, start, length)) break;
        note(start, length);
      }
      p = *end ? end + 1 : end;
    }
    if (pass == 0) {
      lines_.reset(new (std::nothrow) Line[n > 0 ? n : 1]);
      if (!lines_) {
        release();
        tried_ = true;
        return false;
      }
    }
    lineCount_ = n;
  }
  scroll_ = clampInt(scroll_, 0, std::max(0, lineCount_ - 1));
  return true;
}

bool PanelScreen::lineAt(int index, char* out, int size, Style& style) const {
  if (index < 0 || index >= lineCount_ || !lines_ || size <= 0) return false;
  const Line& line = lines_[index];
  std::snprintf(out, static_cast<size_t>(size), "%.*s", line.length, text_.get() + line.start);
  style = line.style;
  return true;
}

void PanelScreen::fetch(ui::App& app) {
  if (net_->startReadme(index_)) {
    netJob_->begin();
    app.push(netJob_);
  } else {
    app.toast("Busy, try again");
  }
}

void PanelScreen::onConfirm(int id, ui::App& app) {
  if (id == kConfirmFetch && canFetch()) fetch(app);
}

void PanelScreen::tick(uint32_t nowMs, ui::App& app) {
  (void)nowMs;
  (void)app;
  // A README that just arrived.
  if (net_ && tried_ && net_->firmwareChanges() != changes_) release();
}

bool PanelScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  if (!tried_) load();
  if (key.action == ui::Action::Enter && missing_) {
    if (canFetch()) {
      app.confirm("Fetch the README over WiFi?", this, kConfirmFetch);
    } else {
      app.toast("Not on the SD card yet");
    }
    return true;
  }
  if (key.action == ui::Action::Char && key.ch == 'r' && readme() && canFetch()) {
    app.confirm(missing_ ? "Fetch the README over WiFi?" : "Fetch the README again?", this,
                kConfirmFetch);
    return true;
  }
  const int last = std::max(0, lineCount_ - visible_);
  switch (key.action) {
    case ui::Action::Up: scroll_ -= 1; break;
    case ui::Action::Down: scroll_ += 1; break;
    case ui::Action::Left: scroll_ -= visible_; break;
    case ui::Action::Right: scroll_ += visible_; break;
    case ui::Action::Char:
      if (key.ch != ' ' || readme() || viewCount() < 2) return false;
      view_ = (view() + 1) % viewCount();
      scroll_ = 0;
      release();
      load();
      return true;
    default: return false;
  }
  scroll_ = clampInt(scroll_, 0, last);
  return true;
}

void PanelScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  if (!tried_) load();
  const int width = body.w - 2 * ui::kMargin;
  canvas.text(ui::kMargin, body.y + 3, card_ ? card_->title : "", ui::kAccent, Font::Small,
              width);
  int top = body.y + kAboutTop + 3;
  if (!readme() && viewCount() > 1) {
    char views[64];
    std::snprintf(views, sizeof(views), "%s  %d/%d   Space: next", viewName(), view() + 1,
                  viewCount());
    canvas.text(ui::kMargin, body.y + 3 + kLineStep, views, ui::kTextDim, Font::Small, width);
    top += kLineStep;
  }
  if (!loaded()) {
    const int mid = body.y + body.h / 2;
    const char* headline = missing_ ? "Not on the SD card yet" : "Can't read this";
    const char* hint = !missing_   ? "Check the SD card"
                       : canFetch() ? "Enter: fetch over WiFi"
                                    : "Fill the SD card from a computer";
    centered(canvas, body, mid - 14, headline, ui::kText);
    canvas.text({body.x, mid + 8, body.w, 10}, hint, ui::kTextDim, Font::Small, Align::Center);
    return;
  }
  const int bottom = body.bottom() - 2;
  visible_ = std::max(1, (bottom - top) / kLineStep);
  scroll_ = clampInt(scroll_, 0, std::max(0, lineCount_ - visible_));
  const int charW = Canvas::charWidth(Font::Small);
  for (int i = scroll_; i < lineCount_ && i < scroll_ + visible_; ++i) {
    const Line& line = lines_[i];
    if (line.length == 0) continue;
    char buffer[kPanelChars + 1];
    std::snprintf(buffer, sizeof(buffer), "%.*s", line.length, text_.get() + line.start);
    uint8_t color = ui::kText;
    int x = ui::kMargin;
    switch (line.style) {
      case Style::Heading: color = ui::kAccent; break;
      case Style::Detail: color = ui::kTextDim, x += kDetailIndent * charW; break;
      case Style::Item:
      case Style::Body: break;
    }
    canvas.text(x, top + (i - scroll_) * kLineStep, buffer, color, Font::Small);
  }
  if (lineCount_ > visible_) {
    scrollMark(canvas, {body.x, top, body.w - 3, visible_ * kLineStep}, visible_, kLineStep,
               lineCount_, scroll_);
  }
}

// ---- Notes ----

void NotesScreen::begin(const CardDetail& card) {
  card_ = &card;
  edit_.release();
  tried_ = false;
  failed_ = false;
  cut_ = false;
  editing_ = false;
  scroll_ = 0;
}

bool NotesScreen::load() {
  if (edit_.active()) return true;
  if (tried_ || !card_) return false;
  tried_ = true;
  std::unique_ptr<char[]> text(new (std::nothrow) char[kMaxNoteBytes + 1]);
  int length = -1;
  if (text && model_.sdCard()) length = model_.noteText(*card_, text.get(), kMaxNoteBytes + 1, cut_);
  if (length < 0 || !edit_.begin(text.get(), kMaxNoteBytes, kAboutChars)) {
    failed_ = true;
    return false;
  }
  // Nothing written yet: ready to type.
  if (length == 0) startEditing();
  return true;
}

void NotesScreen::startEditing() {
  if (!edit_.active() || cut_) return;
  editing_ = true;
  follow();
}

void NotesScreen::follow() {
  int row, column;
  edit_.cursorAt(row, column);
  if (row < scroll_) scroll_ = row;
  if (row >= scroll_ + visible_) scroll_ = row - visible_ + 1;
  scroll_ = clampInt(scroll_, 0, std::max(0, edit_.rowCount() - visible_));
}

void NotesScreen::onHide(ui::App& app) {
  (void)app;
  // A dialog over the editor hides it too, and mustn't lose what's been typed.
  if (editing_) return;
  edit_.release();
  tried_ = false;
}

void NotesScreen::finish(ui::App& app) {
  if (edit_.changed()) {
    app.confirm("Save the note?", this, kConfirmSaveNote);
    return;
  }
  editing_ = false;
  // Nothing was written and nothing was there: back to the card.
  if (edit_.length() == 0) app.pop();
}

void NotesScreen::save(ui::App& app) {
  if (!model_.saveNote(*card_, edit_.text())) {
    app.toast("Can't write the SD card");
    return;
  }
  ++saves_;
  const bool empty = edit_.length() == 0;
  app.toast(empty ? "Note deleted" : "Note saved");
  // Start again from what's on the SD card now, as it reads back.
  editing_ = false;
  edit_.release();
  tried_ = false;
  if (empty) app.pop();
}

void NotesScreen::onConfirm(int id, ui::App& app) {
  if (id == kConfirmSaveNote && editing_) save(app);
}

void NotesScreen::onDecline(int id, ui::App& app) {
  if (id != kConfirmSaveNote || !editing_) return;
  // Thrown away: what's on the SD card is shown again.
  editing_ = false;
  edit_.release();
  tried_ = false;
  scroll_ = 0;
  if (load() && edit_.length() == 0) {
    editing_ = false;
    app.pop();
  }
}

bool NotesScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  load();
  if (!editing_) {
    const int last = std::max(0, (edit_.active() ? edit_.rowCount() : 0) - visible_);
    switch (key.action) {
      case ui::Action::Up: scroll_ -= 1; break;
      case ui::Action::Down: scroll_ += 1; break;
      case ui::Action::Left: scroll_ -= visible_; break;
      case ui::Action::Right: scroll_ += visible_; break;
      case ui::Action::Enter:
        if (cut_) {
          app.toast("Too long to edit here");
        } else if (edit_.active()) {
          startEditing();
        }
        return true;
      default: return false;
    }
    scroll_ = clampInt(scroll_, 0, last);
    return true;
  }

  // Editing: every key is this screen's.
  char c = 0;
  switch (key.action) {
    case ui::Action::Back:
      if (key.ch == ui::kKeyDelete) {
        edit_.backspace();
      } else {
        finish(app);
      }
      break;
    case ui::Action::Enter: c = '\n'; break;
    case ui::Action::Up: edit_.up(); break;
    case ui::Action::Down: edit_.down(); break;
    case ui::Action::Left: edit_.left(); break;
    case ui::Action::Right: edit_.right(); break;
    case ui::Action::Inc: c = '='; break;
    case ui::Action::Dec: c = '-'; break;
    case ui::Action::Char:
      // Releases come through as well, for play views; only presses type.
      if (key.pressed) c = key.ch;
      break;
    default: break;
  }
  if (c && c != '\n' && key.shift) c = ui::shiftedChar(c);
  if (c && !edit_.insert(c) && edit_.length() >= edit_.capacity()) app.toast("The note is full");
  if (editing_) follow();
  return true;
}

void NotesScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  load();
  const int width = body.w - 2 * ui::kMargin;
  // The card's name, and on the right what Enter or ` does, or how full the note is.
  char right[20];
  uint8_t rightColor = ui::kTextDim;
  if (editing_ && edit_.length() > edit_.capacity() - 200) {
    std::snprintf(right, sizeof(right), "%d/%d", edit_.length(), edit_.capacity());
    rightColor = edit_.length() >= edit_.capacity() ? ui::kBad : ui::kWarn;
  } else if (editing_) {
    copyText(right, sizeof(right), "`: done");
  } else if (cut_) {
    copyText(right, sizeof(right), "only its start");
    rightColor = ui::kWarn;
  } else if (edit_.active()) {
    copyText(right, sizeof(right), "Enter: edit");
  } else {
    right[0] = '\0';
  }
  const int rightW = right[0] ? Canvas::textWidth(right, Font::Small) + 8 : 0;
  canvas.text(ui::kMargin, body.y + 3, card_ ? card_->title : "", ui::kAccent, Font::Small,
              width - rightW);
  if (right[0]) {
    canvas.text({ui::kMargin, body.y + 3, width, 8}, right, rightColor, Font::Small,
                Align::Right);
  }

  const int top = body.y + kAboutTop + 3;
  const int bottom = body.bottom() - 2;
  visible_ = std::max(1, (bottom - top) / kLineStep);
  const int mid = body.y + body.h / 2;
  if (!edit_.active()) {
    centered(canvas, body, mid - 14, "Can't read the note", ui::kText);
    canvas.text({body.x, mid + 6, body.w, 10}, "Check the SD card", ui::kTextDim, Font::Small,
                Align::Center);
    return;
  }
  if (editing_) {
    follow();
  } else {
    scroll_ = clampInt(scroll_, 0, std::max(0, edit_.rowCount() - visible_));
  }
  if (edit_.length() == 0) {
    canvas.text(ui::kMargin, top, "Type a note for yourself", ui::kTextDim, Font::Small);
  }

  ui::TextEdit::Row row;
  int index = scroll_;
  const char* text = edit_.text();
  for (bool more = edit_.rowAt(index, row); more && index < scroll_ + visible_; ++index) {
    if (row.length > 0) {
      char buffer[kAboutChars + 1];
      std::snprintf(buffer, sizeof(buffer), "%.*s", row.length, text + row.start);
      canvas.text(ui::kMargin, top + (index - scroll_) * kLineStep, buffer, ui::kText,
                  Font::Small);
    }
    if (row.last) break;
    more = edit_.rowAt(index + 1, row);
  }

  if (editing_ && (app.now() / 400) % 2 == 0) {
    int cursorRow, column;
    edit_.cursorAt(cursorRow, column);
    const int x = ui::kMargin + column * Canvas::charWidth(Font::Small) - 1;
    const int y = top + (cursorRow - scroll_) * kLineStep - 1;
    canvas.fillRect(x, y, 1, 9, ui::kAccent);
  }
  const int rows = edit_.rowCount();
  if (rows > visible_) {
    scrollMark(canvas, {body.x, top, body.w - 3, visible_ * kLineStep}, visible_, kLineStep,
               rows, scroll_);
  }
}

// ---- Card ----

int CardScreen::panelRow() const { return hasPanel() ? notesRow() + 1 : -1; }

int CardScreen::aboutRow() const {
  return hasAbout() ? notesRow() + 1 + (hasPanel() ? 1 : 0) : -1;
}

int CardScreen::rowCount() const {
  return notesRow() + 1 + (hasPanel() ? 1 : 0) + (hasAbout() ? 1 : 0);
}

void CardScreen::build(ui::ListRow* rows) const {
  const int firmwares = detail_.firmwareCount;
  const int n = rowCount();
  for (int i = 0; i < n; ++i) rows[i] = ui::ListRow{};
  int r = 0;
  if (firmwares == 0) {
    rows[r].label = "No firmware to write";
    rows[r].info = true;
    ++r;
  }
  for (int i = 0; i < firmwares; ++i, ++r) {
    rows[r].label = detail_.firmwares[i].name;
    char size[8];
    if (bytes_[i] > 0) {
      formatBytes(bytes_[i], size, sizeof(size));
      if (detail_.firmwares[i].needs16mb) {
        std::snprintf(rows[r].value, sizeof(rows[r].value), "16MB %s", size);
      } else {
        copyText(rows[r].value, sizeof(rows[r].value), size);
      }
    } else {
      std::snprintf(rows[r].value, sizeof(rows[r].value), "%snot on SD",
                    detail_.firmwares[i].needs16mb ? "16MB " : "");
      rows[r].valueColor = ui::kTextDim;
    }
  }
  // Room for the stars, drawn over it.
  rows[r].label = "Score";
  copyText(rows[r].value, sizeof(rows[r].value), model_.sdCard() ? "        " : "no SD card");
  rows[r].valueColor = ui::kTextDim;
  ++r;
  rows[r].label = "Notes";
  rows[r].opens = true;
  if (!model_.sdCard()) {
    copyText(rows[r].value, sizeof(rows[r].value), "no SD card");
    rows[r].valueColor = ui::kTextDim;
  } else if (noteBytes_ == 0) {
    copyText(rows[r].value, sizeof(rows[r].value), "none");
    rows[r].valueColor = ui::kTextDim;
  } else {
    formatBytes(noteBytes_, rows[r].value, sizeof(rows[r].value));
  }
  ++r;
  if (hasPanel()) {
    rows[r].label = detail_.hasPanel() ? "Panel controls" : "README";
    rows[r].opens = true;
    ++r;
  }
  if (hasAbout()) {
    rows[r].label = "About this card";
    rows[r].opens = true;
  }
}

void CardScreen::begin(int index) {
  index_ = index;
  loaded_ = model_.cardDetail(index, detail_);
  selected_ = 0;
  scroll_ = 0;
  visibleRows_ = 0;
  for (uint32_t& b : bytes_) b = 0;
  changes_ = net_ ? net_->firmwareChanges() : 0;
  noteBytes_ = 0;
  noteSaves_ = notes_.saves();
  if (!loaded_) return;
  noteBytes_ = model_.sdCard() ? model_.noteBytes(detail_) : 0;
  detail_.firmwareCount = clampInt(detail_.firmwareCount, 0, kMaxFirmwares);
  int firstOnSd = -1;
  for (int i = 0; i < detail_.firmwareCount; ++i) {
    bytes_[i] = model_.firmwareBytes(detail_.firmwares[i].sha256);
    if (firstOnSd < 0 && bytes_[i] > 0) firstOnSd = i;
  }
  if (firstOnSd >= 0) {
    selected_ = firstOnSd;
  } else if (detail_.firmwareCount == 0 && rowCount() > 1) {
    selected_ = 1;  // past the "No firmware" note
  }
}

// Looks at the SD card again, keeping the selection.
void CardScreen::readSizes() {
  if (!net_) return;
  const uint32_t changes = net_->firmwareChanges();
  if (changes == changes_) return;
  changes_ = changes;
  if (!loaded_) return;
  for (int i = 0; i < detail_.firmwareCount; ++i) {
    bytes_[i] = model_.firmwareBytes(detail_.firmwares[i].sha256);
  }
}

void CardScreen::readNote() {
  if (notes_.saves() == noteSaves_) return;
  noteSaves_ = notes_.saves();
  if (loaded_) noteBytes_ = model_.sdCard() ? model_.noteBytes(detail_) : 0;
}

void CardScreen::tick(uint32_t nowMs, ui::App& app) {
  (void)nowMs;
  (void)app;
  readSizes();
  readNote();
}

void CardScreen::setScore(int stars, ui::App& app) {
  stars = clampInt(stars, 0, kMaxStars);
  if (!model_.sdCard()) {
    app.toast("No SD card");
    return;
  }
  if (!model_.setCardScore(index_, detail_, static_cast<uint8_t>(stars))) {
    app.toast("Can't write the SD card");
    return;
  }
  char text[16];
  starsText(stars, text, sizeof(text));
  app.toast(text);
}

void CardScreen::onConfirm(int id, ui::App& app) {
  if (id != kConfirmFetch || !net_ || !netJob_) return;
  if (net_->startDownload({WriteSource::Kind::CatalogCard, index_, fetchRow_})) {
    netJob_->begin();
    app.push(netJob_);
  } else {
    app.toast("Busy, try again");
  }
}

bool CardScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  if (!loaded_) return false;
  const int count = rowCount();
  ui::ListRow rows[kMaxRows];
  build(rows);
  selected_ = clampInt(selected_, 0, count - 1);
  if (ui::moveSelection(key, rows, count, selected_)) return true;
  const int stars = model_.cardScore(index_);
  if (key.action == ui::Action::Char) {
    if (!key.pressed || key.ch < '0' || key.ch > '0' + kMaxStars) return false;
    setScore(key.ch - '0', app);
    return true;
  }
  if (selected_ == scoreRow()) {
    if (key.action == ui::Action::Inc || key.action == ui::Action::Dec) {
      setScore(stars + (key.action == ui::Action::Inc ? 1 : -1), app);
      return true;
    }
    if (key.action == ui::Action::Enter) {
      // Round from five back to none.
      setScore(stars >= kMaxStars ? 0 : stars + 1, app);
      return true;
    }
  }
  if (key.action != ui::Action::Enter) return false;
  if (detail_.firmwareCount > 0 && selected_ < detail_.firmwareCount) {
    const int row = selected_;
    if (bytes_[row] == 0) {
      if (net_ && netJob_) {
        fetchRow_ = row;
        app.confirm("Fetch it over WiFi now?", this, kConfirmFetch);
      } else {
        app.toast("Not on the SD card yet");
      }
      return true;
    }
    write_.begin({WriteSource::Kind::CatalogCard, index_, row}, detail_.title, bytes_[row],
                 detail_.firmwares[row].needs16mb);
    app.push(&write_);
  } else if (selected_ == notesRow()) {
    if (!model_.sdCard()) {
      app.toast("No SD card");
      return true;
    }
    notes_.begin(detail_);
    app.push(&notes_);
  } else if (selected_ == panelRow()) {
    panel_.begin(index_, detail_);
    app.push(&panel_);
  } else if (selected_ == aboutRow()) {
    about_.begin(detail_.title, detail_.summary);
    app.push(&about_);
  }
  return true;
}

void CardScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  readSizes();  // so a fetch that just ended shows before the next tick
  readNote();
  if (!loaded_) {
    const int mid = body.y + body.h / 2;
    centered(canvas, body, mid - 22, "Can't read this card", ui::kText);
    canvas.text({body.x, mid + 2, body.w, 10}, "Check the SD card", ui::kTextDim, Font::Small,
                Align::Center);
    return;
  }
  const int width = body.w - 2 * ui::kMargin;
  const int maxChars = width / Canvas::charWidth(Font::Small);
  int y = body.y + 3;

  // The title, as large as it fits.
  const bool big = Canvas::textWidth(detail_.title, Font::Medium) <= width;
  canvas.text(ui::kMargin, y, detail_.title, ui::kText, big ? Font::Medium : Font::Small, width);
  y += (big ? 16 : 8) + 3;

  // Version, status and draft; the creator on the same line if it fits, else under them.
  char facts[48] = "";
  auto add = [&](const char* text) {
    const size_t n = std::strlen(facts);
    std::snprintf(facts + n, sizeof(facts) - n, "%s%s", n ? "  " : "", text);
  };
  if (detail_.version[0] && std::strcmp(detail_.version, "-") != 0) {
    char version[kCardVersionLength + 3];
    std::snprintf(version, sizeof(version), "v%s", detail_.version);
    add(version);
  }
  if (detail_.status == 'B') add("beta");
  if (detail_.status == 'W') add("work in progress");
  if (detail_.draft) add("draft");
  char by[kCardCreatorLength + 4] = "";
  if (detail_.creator[0] && std::strcmp(detail_.creator, "-") != 0) {
    std::snprintf(by, sizeof(by), "by %s", detail_.creator);
  }
  const int factsLen = static_cast<int>(std::strlen(facts));
  const int byLen = static_cast<int>(std::strlen(by));
  char first[96];
  if (factsLen && byLen && factsLen + 2 + byLen <= maxChars) {
    std::snprintf(first, sizeof(first), "%s  %s", facts, by);
    by[0] = '\0';
  } else if (factsLen) {
    copyText(first, sizeof(first), facts);
  } else {
    copyText(first, sizeof(first), by);
    by[0] = '\0';
  }
  auto dim = [&](const char* text) {
    if (!text[0]) return;
    canvas.text(ui::kMargin, y, text, ui::kTextDim, Font::Small, width);
    y += kLineStep;
  };
  dim(first);
  dim(by);

  // How many rows the list wants, and so how much of the description can stay.
  const int count = rowCount();
  const int bottom = body.bottom() - 2;
  int descLines = std::min(3, countLines(detail_.shortDescription, maxChars));
  const int keep = std::min(count, 3);
  while (descLines > 0 && bottom - (y + 2 + descLines * kLineStep) < keep * ui::kListRowHeight) {
    --descLines;
  }
  if (descLines > 0) {
    const char* p = detail_.shortDescription;
    const char* start;
    int length;
    for (int i = 0; i < descLines && nextLine(p, maxChars, start, length); ++i) {
      char buffer[48];
      std::snprintf(buffer, sizeof(buffer), "%.*s", length, start);
      canvas.text(ui::kMargin, y, buffer, ui::kText, Font::Small);
      y += kLineStep;
    }
  }
  y += 2;

  const int room = bottom - y;
  const int visible = clampInt(room / ui::kListRowHeight, 1, count);
  visibleRows_ = visible;
  const bool hint = room - visible * ui::kListRowHeight >= kHintHeight;
  ui::ListRow rows[kMaxRows];
  build(rows);
  selected_ = clampInt(selected_, 0, count - 1);
  const Rect area{body.x + 2, y, body.w - 4, visible * ui::kListRowHeight};
  ui::drawList(canvas, area, rows, count, selected_, scroll_);

  const bool scrolls = count > visible;
  const int valueRight = area.right() - (scrolls ? 5 : 0) - 4;
  // The stars, filled for the ones given, in the room the Score row's value leaves.
  const int score = scoreRow();
  if (model_.sdCard() && score >= scroll_ && score < scroll_ + visible) {
    const int stars = model_.cardScore(index_);
    const int rowY = area.y + (score - scroll_) * ui::kListRowHeight;
    const int x = valueRight - (kMaxStars * (kStarSize + 2) - 2);
    for (int i = 0; i < kMaxStars; ++i) {
      drawStar(canvas, x + i * (kStarSize + 2), rowY + 2, i < stars ? ui::kWsGold : ui::kLine);
    }
  }

  // The "16MB " in front of a size is amber, over the same text drawn in the row's colour.
  for (int i = scroll_; i < count && i < scroll_ + visible; ++i) {
    const bool firmware = detail_.firmwareCount > 0 && i < detail_.firmwareCount;
    if (!firmware || !detail_.firmwares[i].needs16mb) continue;
    const int x = valueRight - Canvas::textWidth(rows[i].value, Font::Small);
    const int rowY = area.y + (i - scroll_) * ui::kListRowHeight;
    canvas.text({x, rowY, 5 * Canvas::charWidth(Font::Small), ui::kListRowHeight - 1}, "16MB",
                ui::kWarn, Font::Small, Align::Left);
  }
  if (hint) {
    const char* text = detail_.firmwareCount > 0 ? "Enter: write to a card" : "Enter: open";
    if (net_ && netJob_ && selected_ < detail_.firmwareCount && bytes_[selected_] == 0) {
      text = "Enter: fetch over WiFi";
    }
    if (selected_ == scoreRow()) text = "1-5: stars   0: none";
    if (selected_ == notesRow()) text = noteBytes_ ? "Enter: read it" : "Enter: write one";
    line(canvas, ui::kMargin, area.bottom() + 2, text, ui::kTextDim);
  }
}

// ---- Cards ----

const char* CardsScreen::title() const {
  const char* name = "All cards";
  if (view_ == View::OnSd) name = "On SD card";
  if (view_ == View::ToFetch) name = "Not on SD";
  if (view_ == View::Rated) name = "Rated";
  // No number until there's a catalogue to count.
  const int count = readyCount() > 0 ? rows() : -1;
  if (count >= 0) {
    std::snprintf(title_, sizeof(title_), "%s %d", name, count);
  } else {
    std::snprintf(title_, sizeof(title_), "%s", name);
  }
  return title_;
}

int CardsScreen::readyCount() const {
  if (!model_.sdCard()) return 0;
  const CatalogStatus status = model_.catalog();
  return status.state == CatalogState::Ready ? std::max(0, status.cards) : 0;
}

void CardsScreen::order(int count) {
  orderCount_ = std::min<int>(count, CatalogIndex::kMaxCards);
  for (int i = 0; i < orderCount_; ++i) order_[i] = static_cast<uint16_t>(i);
  const Sort sort = sort_;
  Model& model = model_;
  // Titles compare without case, and a tie keeps the site's order.
  auto byTitle = [](const CardEntry& a, const CardEntry& b) {
    for (int i = 0;; ++i) {
      const int x = std::tolower(static_cast<unsigned char>(a.title[i]));
      const int y = std::tolower(static_cast<unsigned char>(b.title[i]));
      if (x != y || x == 0) return x - y;
    }
  };
  std::stable_sort(order_, order_ + orderCount_, [&](uint16_t l, uint16_t r) {
    CardEntry a, b;
    model.card(l, a);
    model.card(r, b);
    if (sort == Sort::Updated && a.updated != b.updated) return a.updated > b.updated;
    if (sort == Sort::Stars) {
      const uint8_t x = model.cardScore(l);
      const uint8_t y = model.cardScore(r);
      if (x != y) return x > y;
    }
    return byTitle(a, b) < 0;
  });
}

void CardsScreen::rebuild(int count, int anchor) {
  order(count);
  // Where the anchor card falls in the order, to keep it or the nearest one after it.
  int anchorAt = 0;
  while (anchorAt < orderCount_ && order_[anchorAt] != anchor) ++anchorAt;
  // A card that's gone has no place: stay on the same row, as near as the view allows.
  const bool gone = anchorAt == orderCount_;
  listCount_ = 0;
  int row = -1;
  for (int at = 0; at < orderCount_; ++at) {
    const int i = order_[at];
    if (view_ == View::Rated) {
      if (model_.cardScore(i) == 0) continue;
    } else if (view_ != View::All) {
      CardEntry entry;
      if (!model_.card(i, entry) || entry.firmwares == 0) continue;
      const bool onSd = model_.cardOnSd(i) != 0;
      if (onSd != (view_ == View::OnSd)) continue;
    }
    if (row < 0 && at >= anchorAt) row = listCount_;
    list_[listCount_++] = static_cast<uint16_t>(i);
  }
  if (gone) row = selected_;
  // Or the last, when nothing after it is in the view.
  if (row < 0 || row >= listCount_) row = listCount_ - 1;
  selected_ = listCount_ > 0 ? row : 0;
  anchor_ = anchor;
  builtCount_ = count;
  builtChanges_ = net_ ? net_->firmwareChanges() : 0;
  builtScores_ = model_.scoreChanges();
  builtMs_ = lastTickMs_;
}

bool CardsScreen::byStars() const { return view_ == View::Rated || sort_ == Sort::Stars; }

// Brings the list up to date with the catalogue and the SD card, keeping the selection.
void CardsScreen::sync(int count) {
  if (count == 0) {
    builtCount_ = -1;
    listCount_ = 0;
    return;
  }
  const uint32_t changes = net_ ? net_->firmwareChanges() : 0;
  const bool onSdView = view_ == View::OnSd || view_ == View::ToFetch;
  if (count != builtCount_ || (onSdView && changes != builtChanges_) ||
      (byStars() && model_.scoreChanges() != builtScores_)) {
    rebuild(count, listCount_ > 0 && selected_ < listCount_ ? list_[selected_] : anchor_);
  }
}

void CardsScreen::setView(View view) {
  const int count = readyCount();
  sync(count);
  const int anchor = selected();
  view_ = view;
  rebuild(count, anchor);
}

void CardsScreen::setSort(Sort sort) {
  const int count = readyCount();
  sync(count);
  // The selected card stays selected, wherever the new order puts it.
  const int anchor = selected();
  sort_ = sort;
  rebuild(count, anchor);
}

// What's on the SD card changes when a fetch ends, and the page doesn't hear of every one.
void CardsScreen::tick(uint32_t nowMs, ui::App& app) {
  (void)app;
  lastTickMs_ = nowMs;
  const int count = readyCount();
  if ((view_ != View::OnSd && view_ != View::ToFetch) || count == 0) return;
  if (nowMs - builtMs_ >= 2000) {
    rebuild(count, listCount_ > 0 && selected_ < listCount_ ? list_[selected_] : anchor_);
  }
}

bool CardsScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  const int all = readyCount();
  if (all == 0) return false;
  sync(all);
  const int count = rows();
  if (count > 0) {
    selected_ = clampInt(selected_, 0, count - 1);
  } else {
    selected_ = 0;
  }
  const int page = std::max(1, visible_);
  switch (key.action) {
    case ui::Action::Up: selected_ = std::max(0, selected_ - 1); break;
    case ui::Action::Down: selected_ = std::max(0, std::min(count - 1, selected_ + 1)); break;
    case ui::Action::Left: selected_ = std::max(0, selected_ - page); break;
    case ui::Action::Right: selected_ = std::max(0, std::min(count - 1, selected_ + page)); break;
    case ui::Action::Inc:
    case ui::Action::Dec: {
      constexpr int kSorts = 3;
      const int step = key.action == ui::Action::Inc ? 1 : kSorts - 1;
      setSort(static_cast<Sort>((static_cast<int>(sort_) + step) % kSorts));
      app.toast(sort_ == Sort::Title     ? "Sorted A to Z"
                : sort_ == Sort::Updated ? "Newest first"
                                         : "Most stars first");
      return true;
    }
    case ui::Action::Enter:
      if (count > 0) {
        card_.begin(indexAt(selected_));
        app.push(&card_);
      }
      return true;
    case ui::Action::Char: {
      if (!key.pressed) return false;
      if (key.ch == ' ') {
        setView(view_ == View::All       ? View::OnSd
                : view_ == View::OnSd    ? View::ToFetch
                : view_ == View::ToFetch ? View::Rated
                                         : View::All);
        return true;
      }
      const char want = static_cast<char>(std::tolower(static_cast<unsigned char>(key.ch)));
      if (!std::isalnum(static_cast<unsigned char>(want))) return false;
      for (int step = 1; step <= count; ++step) {
        const int r = (selected_ + step) % count;
        CardEntry entry;
        if (!model_.card(indexAt(r), entry)) continue;
        if (std::tolower(static_cast<unsigned char>(entry.title[0])) == want) {
          selected_ = r;
          break;
        }
      }
      break;
    }
    default:
      return false;
  }
  if (count > 0) anchor_ = indexAt(selected_);
  return true;
}

void CardsScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  const int mid = body.y + body.h / 2;
  auto message = [&](const char* title, uint8_t color, const char* detail) {
    centered(canvas, body, mid - 26, title, color);
    wrap(canvas, {body.x + 20, mid, body.w - 40, 30}, detail, ui::kTextDim, true);
  };
  if (!model_.sdCard()) {
    centered(canvas, body, mid - 22, "No SD card", ui::kText);
    canvas.text({body.x, mid + 2, body.w, 10}, "Put one in and restart", ui::kTextDim,
                Font::Small, Align::Center);
    return;
  }
  const CatalogStatus status = model_.catalog();
  const int count = readyCount();
  if (status.state == CatalogState::Building) {
    centered(canvas, body, mid - 26, "Reading the catalogue", ui::kText);
    const Rect track{(body.w - 160) / 2, mid - 2, 160, 8};
    int percent = 0;
    if (status.total > 0) {
      percent = static_cast<int>(
          std::min<uint64_t>(100, static_cast<uint64_t>(status.done) * 100 / status.total));
    }
    ui::drawBar(canvas, track, static_cast<float>(percent) / 100.0f, ui::kAccent, ui::kLine);
    if (status.total > 0) {
      char text[8];
      std::snprintf(text, sizeof(text), "%d%%", percent);
      canvas.text({body.x, track.bottom() + 6, body.w, 10}, text, ui::kText, Font::Small,
                  Align::Center);
    }
    return;
  }
  if (status.state == CatalogState::Broken) {
    message("The catalogue can't be read", ui::kWarn, "Fetch it again from a computer");
    return;
  }
  if (count == 0) {
    message("No catalogue yet", ui::kText,
            net_ ? "Update it on the Network page, or fill the SD card from a computer"
                 : "On a computer, run fetch_cards.py to fill the SD card");
    return;
  }
  sync(count);
  const int rowsInView = rows();
  if (rowsInView == 0) {
    const char* title = view_ == View::OnSd    ? "None on the SD card yet"
                        : view_ == View::Rated ? "No cards rated yet"
                                               : "Every card is on the SD card";
    centered(canvas, body, mid - 14, title, ui::kText);
    if (view_ == View::Rated) {
      canvas.text({body.x, mid + 4, body.w, 10}, "On a card's page, 1-5 give it stars",
                  ui::kTextDim, Font::Small, Align::Center);
    }
    canvas.text({body.x, mid + (view_ == View::Rated ? 16 : 4), body.w, 10}, "Space: show all",
                ui::kTextDim, Font::Small, Align::Center);
    selected_ = 0;
    scroll_ = 0;
    return;
  }
  selected_ = clampInt(selected_, 0, rowsInView - 1);
  anchor_ = indexAt(selected_);

  const Rect all = body.inset(2);
  const Rect area{all.x, all.y, all.w, all.h - kHintHeight};
  const int visible = std::max(1, area.h / ui::kListRowHeight);
  visible_ = visible;
  if (selected_ < scroll_) scroll_ = selected_;
  if (selected_ >= scroll_ + visible) scroll_ = selected_ - visible + 1;
  scroll_ = clampInt(scroll_, 0, std::max(0, rowsInView - visible));

  // Only the rows in view are built.
  constexpr int kMaxVisible = 9;
  const int shown = std::min({visible, rowsInView - scroll_, kMaxVisible});
  ui::ListRow rows[kMaxVisible];
  char labels[kMaxVisible][CardEntry::kTitleLength + 3];
  uint8_t onSd[kMaxVisible];
  uint8_t firmwares[kMaxVisible];
  uint8_t stars[kMaxVisible];
  for (int i = 0; i < shown; ++i) {
    CardEntry entry;
    if (!model_.card(indexAt(scroll_ + i), entry)) entry = CardEntry{};
    std::snprintf(labels[i], sizeof(labels[i]), "  %s", entry.title);
    rows[i].label = labels[i];
    rows[i].opens = true;
    char* value = rows[i].value;
    const char* word = "";
    if (entry.firmwares == 0) {
      copyText(value, sizeof(rows[i].value), "no firmware");
      rows[i].valueColor = ui::kTextDim;
    } else {
      if (entry.status == 'B') {
        word = "beta";
        rows[i].valueColor = ui::kWarn;
      } else if (entry.status == 'W') {
        word = "wip";
        rows[i].valueColor = ui::kTextDim;
      }
      std::snprintf(value, sizeof(rows[i].value), "%s%s%s", word,
                    entry.needs16mb && word[0] ? " " : "", entry.needs16mb ? "16MB" : "");
      if (!word[0] && entry.needs16mb) rows[i].valueColor = ui::kTextDim;
    }
    onSd[i] = model_.cardOnSd(indexAt(scroll_ + i));
    firmwares[i] = entry.firmwares;
    stars[i] = model_.cardScore(indexAt(scroll_ + i));
    if (stars[i] > 0) {
      // Room in front of the words for the number and a star, drawn over it.
      char words[sizeof(rows[i].value)];
      copyText(words, sizeof(words), value);
      std::snprintf(value, sizeof(rows[i].value), "   %s", words);
    }
  }
  const bool scrolls = rowsInView > visible;
  const Rect list{area.x, area.y, area.w - (scrolls ? 5 : 0), area.h};
  int local = 0;
  // The two spaces in each label leave room for the marker.
  ui::drawList(canvas, list, rows, shown, selected_ - scroll_, local);
  for (int i = 0; i < shown; ++i) {
    // How much of the card's firmware is on the SD card: all of it, some, or none.
    int have = 0;
    for (int b = 0; b < firmwares[i]; ++b) have += (onSd[i] >> b) & 1;
    if (have == 0) continue;
    const int x = list.x + 6;
    const int y = list.y + i * ui::kListRowHeight + 3;
    if (have >= firmwares[i]) {
      canvas.fillRect(x, y, 5, 5, ui::kGood);
    } else {
      canvas.rect(x, y, 5, 5, ui::kTextDim);
    }
  }
  for (int i = 0; i < shown; ++i) {
    if (stars[i] == 0) continue;
    // Where drawList put the value: right-aligned, left of the '>'.
    const int x = list.right() - 4 - 10 - Canvas::textWidth(rows[i].value, Font::Small);
    const int y = list.y + i * ui::kListRowHeight;
    const char digit[2] = {static_cast<char>('0' + stars[i]), '\0'};
    canvas.text(x, y + 2, digit, ui::kText, Font::Small);
    drawStar(canvas, x + Canvas::charWidth(Font::Small), y + 2, ui::kWsGold);
  }
  if (scrolls) scrollMark(canvas, area, visible, ui::kListRowHeight, rowsInView, scroll_);
  line(canvas, ui::kMargin, area.bottom() + 2, "A-Z: jump   Space: show   =: sort", ui::kTextDim);
}

// ---- Files ----

bool FilesScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  const int count = model_.localCount();
  selected_ = clampInt(selected_, 0, std::max(0, count - 1));
  switch (key.action) {
    case ui::Action::Up:
      selected_ = std::max(0, selected_ - 1);
      return true;
    case ui::Action::Down:
      selected_ = std::min(std::max(0, count - 1), selected_ + 1);
      return true;
    case ui::Action::Enter: {
      LocalFile file;
      if (!model_.localFile(selected_, file)) return true;
      char name[LocalFile::kNameLength + 1];
      withoutExtension(file.name, name, sizeof(name));
      write_.begin({WriteSource::Kind::LocalFile, selected_, 0}, name, file.bytes);
      app.push(&write_);
      return true;
    }
    case ui::Action::Char:
      if ((key.ch == 'r' || key.ch == 'R') && key.pressed) {
        model_.scanLocal();
        app.toast("Looked again");
        return true;
      }
      return false;
    default:
      return false;
  }
}

void FilesScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  if (!model_.sdCard()) {
    const int mid = body.y + body.h / 2;
    canvas.text({body.x, mid - 22, body.w, 16}, "No SD card", ui::kText, Font::Medium,
                Align::Center);
    canvas.text({body.x, mid + 2, body.w, 10}, "Put one in and restart", ui::kTextDim,
                Font::Small, Align::Center);
    return;
  }
  const int count = model_.localCount();
  if (count == 0) {
    const int mid = body.y + body.h / 2;
    canvas.text({body.x, mid - 26, body.w, 16}, "No files yet", ui::kText, Font::Medium,
                Align::Center);
    wrap(canvas, {body.x + 20, mid, body.w - 40, 30},
         "Copy .uf2 files to wscards/local on the SD card", ui::kTextDim, true);
    return;
  }
  selected_ = clampInt(selected_, 0, count - 1);

  // The hint takes the bottom of the body when there's room beside the list.
  const Rect all = body.inset(2);
  constexpr int kHintHeight = 10;
  const bool hint = (all.h - kHintHeight) / ui::kListRowHeight >= std::min(count, 6);
  const Rect area{all.x, all.y, all.w, hint ? all.h - kHintHeight : all.h};
  const int visible = std::max(1, area.h / ui::kListRowHeight);

  if (selected_ < scroll_) scroll_ = selected_;
  if (selected_ >= scroll_ + visible) scroll_ = selected_ - visible + 1;
  scroll_ = clampInt(scroll_, 0, std::max(0, count - visible));

  // Only the rows in view are built, so the list costs the same stack at 64 files.
  constexpr int kMaxVisible = 9;
  const int shown = std::min({visible, count - scroll_, kMaxVisible});
  ui::ListRow rows[kMaxVisible];
  char names[kMaxVisible][LocalFile::kNameLength + 1];
  const bool scrolls = count > visible;
  const int labelChars = 28;
  for (int i = 0; i < shown; ++i) {
    LocalFile file;
    model_.localFile(scroll_ + i, file);
    withoutExtension(file.name, names[i], sizeof(names[i]));
    if (static_cast<int>(std::strlen(names[i])) > labelChars) names[i][labelChars] = '\0';
    rows[i].label = names[i];
    formatBytes(file.bytes, rows[i].value, sizeof(rows[i].value));
    rows[i].opens = true;
  }
  int local = 0;
  ui::drawList(canvas, {area.x, area.y, area.w - (scrolls ? 5 : 0), area.h}, rows, shown,
               selected_ - scroll_, local);
  if (scrolls) {
    const int trackH = visible * ui::kListRowHeight - 2;
    const int thumbH = std::max(6, trackH * visible / count);
    const int thumbY = area.y + (trackH - thumbH) * scroll_ / std::max(1, count - visible);
    canvas.vline(area.right() - 1, area.y, trackH, ui::kPanelHi);
    canvas.fillRect(area.right() - 2, thumbY, 2, thumbH, ui::kTextDim);
  }
  if (hint) {
    line(canvas, ui::kMargin, area.bottom() + 2, "Enter: write to a card   R: look again",
         ui::kTextDim);
  }
}

// ---- Help ----

void HelpScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  const int width = body.w - 2 * ui::kMargin;
  int y = drawSteps(canvas, body.y + 4) + kParagraphGap;
  y = drawWrapped(canvas, {ui::kMargin, y, width, body.bottom() - y},
                  "Or with the card in: hold the button behind the top knob and tap reset.",
                  ui::kText) +
      kParagraphGap;
  drawWrapped(canvas, {ui::kMargin, y, width, body.bottom() - y},
              "Nothing happens? Power the Workshop System off and on with the cable in.",
              ui::kTextDim);
}

// ---- Slot ----

namespace {

// Enter on the Computer page's row and on the SlotScreen: start a look, or say why not.
void startLook(Model& model, ui::App& app) {
  if (model.link().link != Link::BootRom) {
    app.toast("No Computer connected");
  } else if (!model.startIdentify()) {
    app.toast("Busy, try again");
  }
}

}  // namespace

bool SlotScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  if (key.action == ui::Action::Back) {
    app.pop();
    return true;
  }
  if (key.action == ui::Action::Enter) {
    startLook(model_, app);
    return true;
  }
  return false;
}

void SlotScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  const SlotInfo info = model_.slot();
  const int width = body.w - 2 * ui::kMargin;
  const int mid = body.y + body.h / 2;
  auto hint = [&](const char* text) {
    canvas.text({body.x, body.bottom() - 12, body.w, 10}, text, ui::kTextDim, Font::Small,
                Align::Center);
  };
  auto message = [&](const char* head, uint8_t color, const char* text) {
    const int y = headline(canvas, body.y + 6, head, color);
    drawWrapped(canvas, {ui::kMargin, y, width, body.bottom() - 14 - y}, text, ui::kText);
    hint("Enter: look again");
  };
  switch (info.state) {
    case SlotState::Reading: {
      const int dots = 1 + static_cast<int>((app.now() / 400) % 3);
      char text[32];
      std::snprintf(text, sizeof(text), "Reading the card%.*s%.*s", dots, "...", 3 - dots, "   ");
      centered(canvas, body, mid - 8, text, ui::kText);
      break;
    }
    case SlotState::Known: {
      int y = headline(canvas, body.y + 6, info.title, ui::kGood);
      if (info.firmware[0]) {
        line(canvas, ui::kMargin, y, info.firmware, ui::kText);
        y += kLineStep;
      }
      if (info.cards > 1) {
        char text[48];
        std::snprintf(text, sizeof(text), "and %d other %s share this firmware", info.cards - 1,
                      info.cards == 2 ? "card" : "cards");
        line(canvas, ui::kMargin, y + 2, text, ui::kTextDim);
      }
      hint("Enter: look again");
      break;
    }
    case SlotState::Unlisted:
      message("Not a listed card", ui::kWarn,
              "There's a firmware on it, but not one the catalogue knows. It may be your own, "
              "or an older version.");
      break;
    case SlotState::Blank:
      message("Blank, or no card", ui::kText,
              "Nothing came back but empty space. A new card reads like this, and so does an "
              "empty slot.");
      break;
    case SlotState::NoList:
      message("No list to check", ui::kText,
              "Update the catalogue on the Network page, or fill the SD card from a computer, "
              "then look again.");
      break;
    case SlotState::Failed:
      message("Computer stopped answering", ui::kBad,
              "Reset the Computer with its slot empty, plug it in, put the card in, and look "
              "again.");
      break;
    case SlotState::Unknown:
      centered(canvas, body, mid - 8, "Nothing looked at yet", ui::kTextDim);
      hint("Enter: look");
      break;
  }
}

// ---- Computer ----

void ComputerScreen::build(ui::ListRow* rows) {
  for (int i = 0; i < kRowCount; ++i) rows[i] = ui::ListRow{};
  ui::ListRow& link = rows[kLink];
  link.label = "Computer";
  link.info = true;
  const LinkStatus status = model_.link();
  switch (status.link) {
    case Link::None:
      copyText(link.value, sizeof(link.value), "not connected");
      link.valueColor = ui::kTextDim;
      break;
    case Link::Other:
      std::snprintf(link.value, sizeof(link.value), "%04X:%04X not ready", status.vid,
                    status.pid);
      link.valueColor = ui::kWarn;
      break;
    case Link::BootRom:
      copyText(link.value, sizeof(link.value), "ready for a card");
      link.valueColor = ui::kGood;
      break;
  }
  rows[kHelp].label = "How to connect";
  rows[kHelp].opens = true;
  rows[kSlot].label = "What's in the slot?";
  rows[kSlot].opens = true;
  rows[kRestart].label = "Restart Computer";
}

bool ComputerScreen::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  build(rows);
  if (ui::moveSelection(key, rows, kRowCount, selected_)) return true;
  if (key.action != ui::Action::Enter) return false;
  if (selected_ == kHelp) {
    app.push(&help_);
  } else if (selected_ == kSlot) {
    if (model_.link().link != Link::BootRom) {
      app.toast("No Computer connected");
    } else if (model_.startIdentify()) {
      app.push(&slot_);
    } else {
      app.toast("Busy, try again");
    }
  } else if (selected_ == kRestart) {
    if (model_.link().link != Link::BootRom) {
      app.toast("No Computer connected");
    } else {
      app.confirm("Start the card in the Computer?", this, kConfirmRestart);
    }
  }
  return true;
}

void ComputerScreen::onConfirm(int id, ui::App& app) {
  if (id != kConfirmRestart) return;
  app.toast(model_.restartComputer() ? "Restarting the Computer" : "Couldn't restart it");
}

void ComputerScreen::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  (void)app;
  ui::ListRow rows[kRowCount];
  build(rows);
  selected_ = clampInt(selected_, 0, kRowCount - 1);
  ui::drawList(canvas, body.inset(2), rows, kRowCount, selected_, scroll_);
}

// ---- System ----

int SystemPage::build(ui::App& app, ui::ListRow* rows, Row* ids) {
  const ui::SystemStatus& s = app.status();
  const ui::OtherFirmware* other = app.system().otherFirmware();
  int n = 0;
  auto add = [&](Row id, const char* label) -> ui::ListRow& {
    rows[n] = ui::ListRow{};
    rows[n].label = label;
    ids[n] = id;
    return rows[n++];
  };

  ui::ListRow& brightness = add(kBrightness, "Brightness");
  std::snprintf(brightness.value, sizeof(brightness.value), "%d%%", app.system().brightness());
  brightness.bar = static_cast<float>(app.system().brightness()) / 100.0f;

  // Whether the start-up screen waits for a key, as in the Bay Mud app.
  ui::ListRow& wait = add(kWaitForKey, "Press any key");
  copyText(wait.value, sizeof(wait.value), app.system().waitForKey() ? "On" : "Off");
  wait.valueColor = app.system().waitForKey() ? ui::kText : ui::kTextDim;

  ui::ListRow& sd = add(kSdCard, "SD card");
  copyText(sd.value, sizeof(sd.value), s.sd[0] ? s.sd : "-");
  sd.opens = true;

  if (s.accessory[0]) {
    ui::ListRow& accessory = add(kAccessory, "8mu");
    copyText(accessory.value, sizeof(accessory.value), s.accessory);
    accessory.info = true;
  }

  ui::ListRow& battery = add(kBattery, "Battery");
  battery.info = true;
  ui::formatBattery(s, battery.value, sizeof(battery.value), battery.valueColor);

  ui::ListRow& memory = add(kMemory, "Memory");
  memory.info = true;
  std::snprintf(memory.value, sizeof(memory.value), "%luK free  min %luK",
                static_cast<unsigned long>(s.freeHeap / 1024),
                static_cast<unsigned long>(s.minFreeHeap / 1024));

  ui::ListRow& block = add(kBlock, "Biggest block");
  block.info = true;
  if (s.largestFreeBlock > 0) {
    std::snprintf(block.value, sizeof(block.value), "%luK",
                  static_cast<unsigned long>(s.largestFreeBlock / 1024));
  } else {
    copyText(block.value, sizeof(block.value), "-");
  }

  if (other) {
    std::snprintf(otherLabel_, sizeof(otherLabel_), "Back to %s", other->name);
    ui::ListRow& back = add(kOtherFirmware, otherLabel_);
    copyText(back.value, sizeof(back.value), "restart");
    back.valueColor = ui::kTextDim;
    back.opens = true;
  }

  ui::ListRow& flasher = add(kFlasher, "Flash mode");
  copyText(flasher.value, sizeof(flasher.value), "restart");
  flasher.valueColor = ui::kTextDim;
  flasher.opens = true;

  ui::ListRow& version = add(kVersionRow, "Firmware");
  copyText(version.value, sizeof(version.value), kVersion);
  version.valueColor = ui::kTextDim;
  version.info = true;
  return n;
}

bool SystemPage::onKey(const ui::KeyAction& key, ui::App& app) {
  ui::ListRow rows[kRowCount];
  Row ids[kRowCount];
  const int n = build(app, rows, ids);
  if (ui::moveSelection(key, rows, n, selected_)) return true;
  const Row row = ids[clampInt(selected_, 0, n - 1)];
  const int direction = directionOf(key);
  if (direction != 0) {
    if (row == kBrightness) {
      const int step = key.big ? 25 : 5;
      app.system().setBrightness(static_cast<uint8_t>(
          clampInt(app.system().brightness() + direction * step, ui::kMinBrightness, 100)));
    } else if (row == kWaitForKey) {
      app.system().setWaitForKey(!app.system().waitForKey());
    }
    return true;
  }
  if (key.action != ui::Action::Enter) return false;
  if (row == kWaitForKey) {
    app.system().setWaitForKey(!app.system().waitForKey());
  } else if (row == kSdCard) {
    app.system().runSdTest();
    app.toast("Testing SD card");
  } else if (row == kOtherFirmware) {
    char question[40];
    std::snprintf(question, sizeof(question), "Restart into %s?",
                  app.system().otherFirmware()->name);
    app.confirm(question, this, kConfirmSwitch);
  } else if (row == kFlasher) {
    app.confirm("Restart into the flasher?", this, kConfirmFlasher);
  }
  return true;
}

void SystemPage::onConfirm(int id, ui::App& app) {
  if (id == kConfirmFlasher) app.system().rebootToFlasher();
  if (id == kConfirmSwitch) ui::switchFirmware(app);
}

void SystemPage::draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) {
  ui::ListRow rows[kRowCount];
  Row ids[kRowCount];
  const int n = build(app, rows, ids);
  ui::drawList(canvas, body.inset(2), rows, n, selected_, scroll_);
}

}  // namespace cards
