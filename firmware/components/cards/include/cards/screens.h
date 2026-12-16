#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>

#include "cards/catalog.h"
#include "cards/panel.h"
#include "cards/model.h"
#include "cards/net_model.h"
#include "ui/screen.h"
#include "ui/text_edit.h"
#include "ui/version.h"
#include "ui/widgets.h"

namespace cards {

class NetJobScreen;

constexpr const char* kProductName = "Workshop Cardputer";
constexpr const char* kVersion = ui::kWorkshopVersion;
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

  // Call before pushing: what to write, and what to call it on the screen. `bigCard` says
  // it only fits a 16MB card, which the Insert step then warns about.
  void begin(const WriteSource& source, const char* name, uint32_t bytes, bool bigCard = false);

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
  bool bigCard() const { return bigCard_; }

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
  bool bigCard_ = false;
  Step step_ = Step::Connect;
  JobStatus job_;
};

// A card's long description, scrolled a line at a time. Borrows the text; it doesn't copy.
class AboutScreen : public ui::Screen {
 public:
  void begin(const char* title, const char* text);

  const char* title() const override { return "About"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  const char* heading_ = "";
  const char* text_ = "";
  int scroll_ = 0;     // the first line shown
  int lineCount_ = 0;  // found by begin()
  int visible_ = 10;   // lines that fit, as last drawn

 public:
  int scroll() const { return scroll_; }
  int lineCount() const { return lineCount_; }
  int visibleLines() const { return visible_; }
};

// What the Computer's panel does with a card in it: its knobs, switch, jacks and LEDs, one
// view at a time, or the card's README when its panel says nothing. Pushed from
// CardScreen. What it shows is read from the SD card when it's shown and let go when it's
// hidden, so it takes no memory the rest of the time.
//
//   ; .     a line        , /     a screenful
//   Space   the next view: each switch position, or each of the card's own layouts
//   Enter   a README not on the SD card: fetch it over WiFi
//   r       a README: fetch it again
class PanelScreen : public ui::Screen {
 public:
  explicit PanelScreen(Model& model) : model_(model) {}

  // Lets a README be fetched over WiFi, showing the job on `job`. Either may be null.
  void setNet(NetModel* net, NetJobScreen* job) {
    net_ = net;
    netJob_ = job;
  }

  // Call before pushing: the card's place in the catalogue, and what's known of it.
  // Borrows `card`, which must stay as it is while this is shown. It opens on the view the
  // site shows first.
  void begin(int index, const CardDetail& card);

  const char* title() const override { return readme() ? "README" : "Panel"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onHide(ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

  // How the text is drawn, a style for each line.
  enum class Style : uint8_t { Heading, Item, Detail, Body };

  // A README rather than a panel.
  bool readme() const { return card_ && !card_->hasPanel() && card_->hasReadme(); }
  // The text is in memory.
  bool loaded() const { return text_ != nullptr; }
  // The README isn't on the SD card.
  bool missing() const { return missing_; }
  int view() const { return view_ < 0 ? 0 : view_; }
  int viewCount() const { return panel_.loaded() ? panel_.viewCount() : 1; }
  const char* viewName() const { return panel_.loaded() ? panel_.viewName(view()) : ""; }
  int scroll() const { return scroll_; }
  int lineCount() const { return lineCount_; }
  int visibleLines() const { return visible_; }
  // One line as drawn, into `out`. False past the last.
  bool lineAt(int index, char* out, int size, Style& style) const;

 private:
  struct Line {
    uint16_t start = 0;
    uint8_t length = 0;
    Style style = Style::Body;
  };
  // Builds the text when `out` is set, or counts how much it needs when it isn't.
  int build(char* out) const;
  bool load();
  void release();
  void fetch(ui::App& app);
  bool canFetch() const { return net_ && netJob_ && readme(); }

  Model& model_;
  NetModel* net_ = nullptr;
  NetJobScreen* netJob_ = nullptr;
  uint32_t changes_ = 0;  // net_'s firmwareChanges() when the text was read
  int index_ = -1;
  const CardDetail* card_ = nullptr;
  CardPanel panel_;
  std::unique_ptr<char[]> text_;
  std::unique_ptr<Line[]> lines_;
  int lineCount_ = 0;
  int scroll_ = 0;
  int visible_ = 10;
  int view_ = -1;  // -1 until the panel is read: then the one the site shows first
  bool tried_ = false;
  bool missing_ = false;
};

// The user's own note on a card: plain text, kept on the SD card as notes/<id>.txt so it
// can be written and read on a computer too. Pushed from CardScreen. The note is read when
// it's shown and let go when it's hidden, unless it's being edited.
//
// Reading   ; .  a line     , /  a screenful     Enter  edit
// Editing   every plain key types, with Shift for capitals and the symbols on the keycaps;
//           Fn with ; . , / moves the cursor; Enter breaks the line; Del rubs out; `
//           finishes, asking whether to save a change. Tab and the Fn shortcuts do nothing
//           until it's finished, so nothing typed is lost.
//
// A note with nothing in it opens ready to type. One longer than kMaxNoteBytes shows its
// start, and can't be edited here.
class NotesScreen : public ui::Screen {
 public:
  explicit NotesScreen(Model& model) : model_(model) {}

  // Call before pushing. Borrows `card`, which must stay as it is while this is shown.
  void begin(const CardDetail& card);

  const char* title() const override { return "Note"; }
  bool playView() const override { return editing_; }
  bool holdsKeys() const override { return editing_; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onHide(ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;
  void onDecline(int id, ui::App& app) override;

  bool editing() const { return editing_; }
  // The note is in memory.
  bool loaded() const { return edit_.active(); }
  // It couldn't be read.
  bool failed() const { return failed_; }
  // It's longer than can be shown whole.
  bool cut() const { return cut_; }
  const ui::TextEdit& text() const { return edit_; }
  int scroll() const { return scroll_; }
  int visibleLines() const { return visible_; }
  // Goes up each time the note is written to the SD card.
  uint32_t saves() const { return saves_; }

 private:
  bool load();
  void startEditing();
  void finish(ui::App& app);
  void save(ui::App& app);
  // Scrolls so the cursor's row shows.
  void follow();

  Model& model_;
  const CardDetail* card_ = nullptr;
  ui::TextEdit edit_;
  bool tried_ = false;  // load() has been tried since begin() or the last release
  bool failed_ = false;
  bool cut_ = false;
  bool editing_ = false;
  int scroll_ = 0;
  int visible_ = 10;
  uint32_t saves_ = 0;
};

// One card from the catalogue: who made it, what it does, and its firmwares. Enter on a
// firmware that's on the SD card opens the WriteScreen for it. Below them, the stars the
// user has given the card: 1 to 5 give it that many from anywhere on the page, 0 takes
// them away, and = - or Enter on the Score row step them. Then the user's note on it.
class CardScreen : public ui::Screen {
 public:
  CardScreen(Model& model, WriteScreen& write) : model_(model), write_(write) {}

  // Call before pushing. Reads the card's details from the SD card.
  void begin(int index);

  // Lets Enter on a firmware that isn't on the SD card fetch it over WiFi, showing the job
  // on `job`. Either may be null, which leaves it as a note that it isn't there.
  void setNet(NetModel* net, NetJobScreen* job) {
    net_ = net;
    netJob_ = job;
    panel_.setNet(net, job);
  }

  const char* title() const override { return "Card"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

  int index() const { return index_; }
  bool loaded() const { return loaded_; }
  int selectedRow() const { return selected_; }
  const AboutScreen& about() const { return about_; }
  const PanelScreen& panel() const { return panel_; }
  const NotesScreen& notes() const { return notes_; }
  // The size of the card's note on the SD card as last read, 0 for none.
  uint32_t noteBytes() const { return noteBytes_; }
  // List rows the last draw had room for; 0 before the first draw.
  int visibleRows() const { return visibleRows_; }
  // A firmware's size on the SD card as last read, 0 if it isn't there.
  uint32_t bytesOnSd(int row) const {
    return row >= 0 && row < kMaxFirmwares ? bytes_[row] : 0;
  }
  // Where the Score row is, and the Notes row under it.
  int scoreRow() const { return std::max(1, detail_.firmwareCount); }
  int notesRow() const { return scoreRow() + 1; }

 private:
  // The firmwares (or the line saying there are none), Score, Notes, Panel or README, and
  // About.
  static constexpr int kMaxRows = kMaxFirmwares + 4;

  void readSizes();
  // Looks at the note's size again when it's been saved.
  void readNote();
  void setScore(int stars, ui::App& app);

  Model& model_;
  WriteScreen& write_;
  NetModel* net_ = nullptr;
  NetJobScreen* netJob_ = nullptr;
  uint32_t changes_ = 0;  // net_'s firmwareChanges() when the sizes were read
  int fetchRow_ = 0;      // the firmware the dialog asked about
  AboutScreen about_;
  PanelScreen panel_{model_};
  NotesScreen notes_{model_};
  uint32_t noteBytes_ = 0;   // the note's size on the SD card, 0 for none
  uint32_t noteSaves_ = 0;   // notes_.saves() when it was read
  int index_ = -1;
  bool loaded_ = false;
  CardDetail detail_;                    // about 2.8KB, so this screen is never on a stack
  uint32_t bytes_[kMaxFirmwares] = {};   // each firmware's size on the SD card, 0 if absent
  int selected_ = 0;                     // a firmware, or the Panel or About row after them
  int scroll_ = 0;
  int visibleRows_ = 0;

  int rowCount() const;
  void build(ui::ListRow* rows) const;
  bool hasAbout() const { return detail_.summary[0] != '\0'; }
  bool hasPanel() const { return detail_.hasPanel() || detail_.hasReadme(); }
  // Where the panel row and the About row are; -1 when there isn't one.
  int panelRow() const;
  int aboutRow() const;
};

// The catalogue: every card the Workshop Computer site lists. The first page. Space cycles
// the list between all of them, the ones with firmware on the SD card, the ones with
// firmware still to fetch, and the ones the user has given stars. = steps the order from
// A to Z by title, to the most recently updated first, to the most stars first; - steps
// back.
class CardsScreen : public ui::Screen {
 public:
  enum class View : uint8_t { All, OnSd, ToFetch, Rated };
  enum class Sort : uint8_t { Title, Updated, Stars };

  CardsScreen(Model& model, CardScreen& card) : model_(model), card_(card) {}

  // With a network, the note for a missing catalogue points at the Network page, and a fetch
  // that finishes updates the filtered views at once.
  void setNet(NetModel* net) { net_ = net; }

  // Says which cards are showing and how many, so two views that look alike can be told
  // apart: "All cards 148", "On SD card 3", "Not on SD 137", "Rated 12". The header has
  // room for about 15 characters beside the page dots.
  const char* title() const override;
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void tick(uint32_t nowMs, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

  // The catalogue index of the selected card. In an empty view, the card selected before it.
  int selected() const { return rows() > 0 ? indexAt(selected_) : anchor_; }
  // Its position in the list as shown.
  int row() const { return selected_; }
  int scroll() const { return scroll_; }
  View view() const { return view_; }
  Sort sort() const { return sort_; }
  // How many cards the current view lists.
  int rows() const { return view_ == View::All ? readyCount() : listCount_; }
  // List rows the last draw had room for.
  int visibleRows() const { return visible_; }

 private:
  int readyCount() const;
  int indexAt(int row) const { return list_[row]; }
  void rebuild(int count, int anchor);
  void sync(int count);
  void setView(View view);
  void setSort(Sort sort);
  // The view or the order depends on the stars.
  bool byStars() const;
  // Puts every card in order_, sorted as sort_ says.
  void order(int count);

  Model& model_;
  CardScreen& card_;
  NetModel* net_ = nullptr;
  View view_ = View::All;
  Sort sort_ = Sort::Title;
  int selected_ = 0;  // a row of the view
  int scroll_ = 0;
  int visible_ = 8;
  int anchor_ = 0;    // the catalogue index last selected
  // Every catalogue index, sorted.
  uint16_t order_[CatalogIndex::kMaxCards] = {};
  int orderCount_ = 0;
  // The catalogue indexes the view shows, in order_'s order.
  uint16_t list_[CatalogIndex::kMaxCards] = {};
  int listCount_ = 0;
  int builtCount_ = -1;       // the catalogue size the list was built for, -1 for no list
  uint32_t builtChanges_ = 0;  // net_'s firmwareChanges() then
  uint32_t builtScores_ = 0;   // the model's scoreChanges() then
  uint32_t lastTickMs_ = 0;
  uint32_t builtMs_ = 0;
  mutable char title_[20] = "";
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

// Reads the card in the Computer's slot and says which one it is. Pushed over the Computer
// page; each draw shows what Model::slot() has got to. It changes nothing on the card, so it
// isn't an overlay.
class SlotScreen : public ui::Screen {
 public:
  explicit SlotScreen(Model& model) : model_(model) {}

  const char* title() const override { return "Card in the slot"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;

 private:
  Model& model_;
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
  enum Row { kLink, kHelp, kSlot, kRestart, kRowCount };
  void build(ui::ListRow* rows);

  Model& model_;
  int selected_ = kHelp;
  int scroll_ = 0;
  HelpScreen help_;
  SlotScreen slot_{model_};
};

// Brightness, SD card, battery, memory, and the way back to the ESP32's own flasher.
class SystemPage : public ui::Screen {
 public:
  const char* title() const override { return "System"; }
  bool onKey(const ui::KeyAction& key, ui::App& app) override;
  void draw(ui::Canvas& canvas, const ui::Rect& body, ui::App& app) override;
  void onConfirm(int id, ui::App& app) override;

 private:
  enum Row {
    kBrightness,
    kWaitForKey,
    kSdCard,
    kAccessory,  // only when the board has something to say about it, e.g. an 8mu
    kBattery,
    kMemory,
    kBlock,
    kOtherFirmware,  // only when the board holds Bay Mud too
    kFlasher,
    kVersionRow,
    kRowCount,
  };
  // Fills the rows shown, in order, and which Row each is. Returns how many.
  int build(ui::App& app, ui::ListRow* rows, Row* ids);

  int selected_ = 0;
  int scroll_ = 0;
  char otherLabel_[28] = "";
};

}  // namespace cards
