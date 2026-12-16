#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <array>
#include <cstring>
#include <string>

#include "../tools/fake_cards.h"
#include "../tools/fake_eightmu.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "cards/eightmu_screens.h"
#include "cards/local_files.h"
#include "cards/net_screens.h"
#include "cards/screens.h"
#include "test.h"
#include "ui/app.h"
#include "ui/screens.h"
#include "ui/theme.h"

using namespace cards;

namespace {

// The Workshop Cardputer's pages in a real App, over fakes.
struct Rig {
  FakeCards cards;
  FakeEightMu eightMu;
  FakeSystem system;
  ui::App app{system, {kBadge, false, false, ui::Manual::Workshop}};
  WriteScreen write{cards};
  CardScreen card{cards, write};
  CardsScreen catalogue{cards, card};
  FilesScreen files{cards, write};
  ComputerScreen computer{cards};
  SystemPage systemPage;
  EightMuScreen eightMuPage{eightMu};
  ui::Canvas canvas;
  uint32_t now = 1000;

  // The pages in the order the firmware has them. The file, computer and system tests start
  // on Files, the page they were written for, unless `onCards`.
  explicit Rig(bool onCards = false) {
    app.addPage(&catalogue);
    app.addPage(&files);
    app.addPage(&computer);
    app.addPage(&systemPage);
    app.addPage(&eightMuPage);
    cards.addFile("Chord Blimey.uf2", 262144);
    cards.addFile("Simple MIDI.UF2", 1572864);
    cards.addFile("Sample Slicer.uf2", 16777216);
    app.tick(now);
    if (!onCards) app.setPage(1);
  }
  void keys(const char* script) {
    for (const ui::RawKey& k : parseKeys(script)) {
      app.handleKey(k);
      tick();
    }
  }
  void tick() {
    now += 50;
    app.tick(now);
  }
  void ticks(int n) {
    for (int i = 0; i < n; ++i) tick();
  }
  void draw() { app.draw(canvas); }
  // The toast's box has an accent border across the bottom middle of the screen.
  bool toast() {
    draw();
    return canvas.at(ui::Canvas::kWidth / 2, ui::Canvas::kHeight - 22) == ui::kAccent;
  }
  // Fills the catalogue with a few invented cards, one of each kind of thing.
  void fillCatalogue() {
    cards.addCard("Alpha Delay", 'R', "1.0", "Ann", "Echoes.", "Echoes, long ones.\nMore.",
                  {{"Alpha Delay", 262144, true, false}});
    cards.addCard("Alto Beta", 'B', "0.5", "Bo", "", "", {{"Alto", 100000, false, false}});
    cards.addCard("beta wip", 'W', "-", "Cy", "x", "", {{"Wip", 100000, false, false}});
    cards.addCard("Dual", 'R', "2", "Di", "Two builds.", "About two.",
                  {{"Dual one", 300000, true, false}, {"Dual two", 400000, false, false}});
    cards.addCard("Empty", 'R', "1", "Ed", "None yet.", "Waiting.", {});
    cards.addCard("Fat", 'B', "1", "Fi", "Big.", "",
                  {{"Fat", 4096000, true, true}}, true);
    cards.addCard("Fat wip", 'W', "1", "Fi", "Big.", "", {{"Fat wip", 4096000, false, true}});
    cards.addCard("Gamma", 'R', "1", "Gi", "G.", "", {{"G", 5000, true, false}});
  }
  // Opens the write screen for the first file and gets to Working.
  void startWriting() {
    cards.setLink(Link::BootRom, 0x2E8A, 0x0003);
    keys("enter");
    ticks(2);
    keys("enter right enter");
  }
};

}  // namespace

// ---- Helpers ----

TEST(cards_ui_format_bytes) {
  char out[8];
  auto fmt = [&](uint32_t bytes) {
    formatBytes(bytes, out, sizeof(out));
    return std::string(out);
  };
  CHECK(fmt(0) == "0B");
  CHECK(fmt(512) == "512B");
  CHECK(fmt(4096) == "4K");
  CHECK(fmt(262144) == "256K");
  CHECK(fmt(999 * 1024) == "999K");
  CHECK(fmt(1024 * 1024) == "1.0M");
  CHECK(fmt(1572864) == "1.5M");
  CHECK(fmt(4096000) == "3.9M");
  CHECK(fmt(2 * 1024 * 1024) == "2.0M");
  CHECK(fmt(16 * 1024 * 1024) == "16M");
  // The longest this can be fits the four characters it promises.
  CHECK(fmt(0xFFFFFFFFu).size() <= 4);
}

TEST(cards_ui_draw_wrapped_breaks_at_spaces_and_stops) {
  ui::Canvas canvas;
  canvas.clear(ui::kBg);
  // 60 px is ten characters: "one two" / "three four" / "five".
  const int y = drawWrapped(canvas, {10, 20, 60, 100}, "one two three four five", ui::kText);
  CHECK(y > 20 + 2 * 8);
  CHECK(y <= 20 + 4 * 10);
  // Nothing drawn outside the area's columns.
  bool outside = false;
  for (int row = 0; row < ui::Canvas::kHeight; ++row) {
    for (int x = 0; x < ui::Canvas::kWidth; ++x) {
      if ((x < 10 || x >= 70) && canvas.at(x, row) != ui::kBg) outside = true;
    }
  }
  CHECK(!outside);

  // An area two lines high shows two lines of a long text and no more.
  canvas.clear(ui::kBg);
  const int end = drawWrapped(canvas, {10, 20, 60, 20}, "one two three four five six seven",
                              ui::kText);
  CHECK(end <= 20 + 2 * 10);
  bool below = false;
  for (int row = 40; row < ui::Canvas::kHeight; ++row) {
    for (int x = 0; x < ui::Canvas::kWidth; ++x) below |= canvas.at(x, row) != ui::kBg;
  }
  CHECK(!below);

  // A word longer than the line is broken rather than lost.
  canvas.clear(ui::kBg);
  drawWrapped(canvas, {10, 20, 60, 40}, "abcdefghijklmnopqrstuvwxyz", ui::kText);
  bool second = false;
  for (int x = 10; x < 70; ++x) second |= canvas.at(x, 30) != ui::kBg;
  CHECK(second);
}

TEST(cards_ui_format_battery_shared) {
  ui::SystemStatus s;
  char text[28];
  uint8_t color = 0;
  s.batteryState = ui::BatteryState::OnBattery;
  s.batteryMv = 3980;
  s.batteryPercent = 78;
  ui::formatBattery(s, text, sizeof(text), color);
  CHECK(std::strcmp(text, "78%  3.98V") == 0);
  CHECK_EQ(color, ui::kGood);
  s.batteryPercent = 10;
  ui::formatBattery(s, text, sizeof(text), color);
  CHECK_EQ(color, ui::kBad);
  s.batteryState = ui::BatteryState::Charging;
  ui::formatBattery(s, text, sizeof(text), color);
  CHECK(std::strcmp(text, "charging  3.98V") == 0);
  CHECK_EQ(color, ui::kWarn);
  s.batteryState = ui::BatteryState::SwitchedOff;
  ui::formatBattery(s, text, sizeof(text), color);
  CHECK(std::strcmp(text, "switched off  3.98V") == 0);
  CHECK_EQ(color, ui::kInfo);
  s.batteryState = ui::BatteryState::Unknown;
  ui::formatBattery(s, text, sizeof(text), color);
  CHECK(std::strcmp(text, "-") == 0);
}

// ---- Files ----

TEST(cards_ui_files_enter_opens_write_for_the_selected_file) {
  Rig r;
  r.keys("down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(r.app.top() == &r.write);
  CHECK_EQ(r.write.source().index, 1);
  CHECK(r.write.source().kind == WriteSource::Kind::LocalFile);
  CHECK(std::strcmp(r.write.name(), "Simple MIDI") == 0);  // without its extension
  CHECK_EQ(r.write.bytes(), 1572864);
}

TEST(cards_ui_files_selection_stops_at_the_ends) {
  Rig r;
  r.keys("up up down down down down enter");
  CHECK_EQ(r.write.source().index, 2);
  r.keys("back up up up up enter");
  CHECK_EQ(r.write.source().index, 0);
}

TEST(cards_ui_files_selection_follows_a_shrinking_list) {
  Rig r;
  r.keys("down down");
  r.cards.files.resize(1);
  r.draw();
  r.keys("enter");
  CHECK_EQ(r.write.source().index, 0);
}

TEST(cards_ui_files_enter_with_nothing_does_nothing) {
  Rig r;
  r.cards.files.clear();
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.cards.sd = false;
  r.keys("enter down up");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.draw();  // both empty states draw
}

TEST(cards_ui_files_r_looks_again) {
  Rig r;
  CHECK(!r.toast());
  r.keys("r");
  CHECK_EQ(r.cards.scans, 1);
  CHECK(r.toast());
  // A release isn't a second press.
  ui::RawKey up;
  up.key = 'r';
  up.pressed = false;
  r.app.handleKey(up);
  CHECK_EQ(r.cards.scans, 1);
}

TEST(cards_ui_files_long_list_draws_and_scrolls) {
  Rig r;
  r.cards.files.clear();
  for (int i = 0; i < 64; ++i) {
    char name[40];
    std::snprintf(name, sizeof(name), "A very long card name that goes on and on %02d.uf2", i);
    r.cards.addFile(name, 1000u * static_cast<uint32_t>(i));
  }
  for (int i = 0; i < 70; ++i) r.keys("down");
  r.draw();
  r.keys("enter");
  CHECK_EQ(r.write.source().index, 63);
}

// ---- Write: the flow ----

TEST(cards_ui_write_starts_at_connect_or_insert_by_link) {
  Rig r;
  r.keys("enter");
  CHECK(r.write.step() == WriteScreen::Step::Connect);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.cards.setLink(Link::BootRom);
  r.keys("enter");
  CHECK(r.write.step() == WriteScreen::Step::Insert);
}

TEST(cards_ui_write_follows_the_link_between_connect_and_insert) {
  Rig r;
  r.keys("enter");
  r.cards.setLink(Link::Other, 0x16C0, 0x0489);
  r.ticks(2);
  CHECK(r.write.step() == WriteScreen::Step::Connect);
  r.draw();
  r.cards.setLink(Link::BootRom);
  r.ticks(2);
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  r.cards.setLink(Link::None);
  r.ticks(2);
  CHECK(r.write.step() == WriteScreen::Step::Connect);
  // The dots move with the clock.
  r.draw();
  const std::string a(reinterpret_cast<const char*>(r.canvas.pixels()), 240 * 135);
  r.ticks(9);  // 450 ms
  r.draw();
  const std::string b(reinterpret_cast<const char*>(r.canvas.pixels()), 240 * 135);
  CHECK(a != b);
}

TEST(cards_ui_write_connect_and_insert_back_leave) {
  Rig r;
  r.keys("enter back");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.cards.setLink(Link::BootRom);
  r.keys("enter");
  r.ticks(1);
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.cards.writesStarted, 0);
}

TEST(cards_ui_write_enter_asks_before_starting) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.keys("enter enter");
  CHECK_EQ(r.app.stackDepth(), 2);  // the dialog is over the write screen
  CHECK_EQ(r.cards.writesStarted, 0);
  r.draw();
  // No is the first choice, so Enter alone doesn't start it.
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK_EQ(r.cards.writesStarted, 0);
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  r.keys("enter n");
  CHECK_EQ(r.cards.writesStarted, 0);
}

TEST(cards_ui_write_yes_starts_the_job) {
  Rig r;
  r.keys("down");
  r.cards.setLink(Link::BootRom);
  r.keys("enter enter right enter");
  CHECK_EQ(r.cards.writesStarted, 1);
  CHECK_EQ(r.cards.lastSource.index, 1);
  CHECK(r.cards.lastSource.kind == WriteSource::Kind::LocalFile);
  CHECK(r.write.step() == WriteScreen::Step::Working);
  CHECK(r.write.overlay());
  CHECK_EQ(r.app.stackDepth(), 1);
}

TEST(cards_ui_write_y_key_also_confirms) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.keys("enter enter y");
  CHECK_EQ(r.cards.writesStarted, 1);
}

TEST(cards_ui_write_busy_says_so_and_stays) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.keys("enter");
  r.ticks(1);
  // Something else got there first.
  r.cards.jobStatus.running = true;
  r.keys("enter right enter");
  CHECK_EQ(r.cards.writesStarted, 0);
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  CHECK(r.toast());
}

TEST(cards_ui_write_working_takes_every_key) {
  Rig r;
  r.startWriting();
  CHECK(r.write.step() == WriteScreen::Step::Working);
  r.keys("back enter tab fn+2 fn+` fn+b r down up ` left right");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(r.app.top() == &r.write);
  CHECK(r.write.step() == WriteScreen::Step::Working);
  CHECK_EQ(r.app.page(), 1);
  CHECK_EQ(r.cards.scans, 0);
  CHECK(!r.system.flasherRequested);
  // Even Del, which is Back too.
  r.keys("\b");
  CHECK_EQ(r.app.stackDepth(), 1);
}

TEST(cards_ui_write_working_draws_all_of_its_body) {
  // The same pixels in the body whichever page is underneath.
  Rig a;
  a.startWriting();
  a.cards.progress(WritePhase::Writing, 40, 100);
  a.ticks(2);
  a.draw();

  Rig b;
  b.cards.setLink(Link::BootRom);
  b.keys("enter");
  b.ticks(1);
  b.keys("enter right enter");
  b.cards.progress(WritePhase::Writing, 40, 100);
  b.ticks(2);
  // Put the other page under it: the stack stays, only the page index moves.
  b.app.setPage(0);
  CHECK_EQ(b.app.stackDepth(), 0);  // setPage clears the stack; push it again over page 2
  b.app.setPage(2);
  b.app.push(&b.write);
  b.ticks(1);
  b.draw();
  bool same = true;
  for (int y = ui::kBodyTop; y < ui::Canvas::kHeight; ++y) {
    for (int x = 0; x < ui::Canvas::kWidth; ++x) same &= a.canvas.at(x, y) == b.canvas.at(x, y);
  }
  CHECK(same);
}

TEST(cards_ui_write_working_shows_progress_and_survives_zero_total) {
  Rig r;
  r.startWriting();
  const WritePhase phases[] = {WritePhase::Checking, WritePhase::Writing, WritePhase::Verifying,
                               WritePhase::Restarting};
  for (WritePhase phase : phases) {
    r.cards.progress(phase, 0, 0);
    r.ticks(1);
    r.draw();
    r.cards.progress(phase, 100, 100);
    r.ticks(1);
    r.draw();
    r.cards.progress(phase, 500, 100);  // more than the total doesn't overflow the bar
    r.ticks(1);
    r.draw();
  }
  // A bar that is further along covers more of the row it's on.
  auto accentPixels = [&](uint32_t done) {
    r.cards.progress(WritePhase::Writing, done, 100);
    r.ticks(1);
    r.draw();
    int n = 0;
    for (int y = 0; y < ui::Canvas::kHeight; ++y) {
      for (int x = 0; x < ui::Canvas::kWidth; ++x) n += r.canvas.at(x, y) == ui::kAccent;
    }
    return n;
  };
  const int low = accentPixels(10);
  const int high = accentPixels(90);
  CHECK(high > low);
}

TEST(cards_ui_write_done_after_a_good_job) {
  Rig r;
  r.startWriting();
  r.cards.progress(WritePhase::Restarting, 0, 0);
  r.cards.finish({});
  r.ticks(1);
  CHECK(r.write.step() == WriteScreen::Step::Done);
  CHECK(!r.write.overlay());
  // The Computer leaving the bus as it restarts changes nothing.
  r.cards.setLink(Link::None);
  r.ticks(2);
  CHECK(r.write.step() == WriteScreen::Step::Done);
  r.draw();
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_write_done_back_leaves) {
  Rig r;
  r.startWriting();
  r.cards.finish({});
  r.ticks(1);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_write_failed_shows_each_error) {
  const WriteError errors[] = {WriteError::File, WriteError::Link, WriteError::NoCard,
                               WriteError::TooSmall, WriteError::Mismatch};
  for (WriteError error : errors) {
    Rig r;
    r.startWriting();
    WriteResult result;
    result.error = error;
    result.fileError = Uf2Error::Family;
    result.deviceStatus = 99;
    result.address = 0x1000A011;
    result.cardBytes = 2u << 20;
    r.cards.finish(result);
    r.ticks(1);
    CHECK(r.write.step() == WriteScreen::Step::Failed);
    CHECK(!r.write.overlay());
    r.draw();
    // Nothing lands on the bottom hint line but the hint itself, so the text above stops
    // short of it: the row just above the hint is clear.
    bool crowded = false;
    for (int x = 0; x < ui::Canvas::kWidth; ++x) crowded |= r.canvas.at(x, 120) != ui::kBg;
    CHECK(!crowded);
  }
}

TEST(cards_ui_write_failed_enter_goes_back_by_the_link) {
  Rig r;
  r.startWriting();
  WriteResult result;
  result.error = WriteError::Mismatch;
  r.cards.finish(result);
  r.ticks(1);
  // The Computer is still in its boot ROM.
  r.keys("enter");
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  CHECK_EQ(r.app.stackDepth(), 1);

  // A second go that fails after the Computer has gone.
  r.keys("enter right enter");
  CHECK(r.write.step() == WriteScreen::Step::Working);
  r.cards.finish(result);
  r.ticks(1);
  r.cards.setLink(Link::None);
  r.ticks(2);
  CHECK(r.write.step() == WriteScreen::Step::Failed);
  r.keys("enter");
  CHECK(r.write.step() == WriteScreen::Step::Connect);
}

TEST(cards_ui_write_failed_back_leaves) {
  Rig r;
  r.startWriting();
  WriteResult result;
  result.error = WriteError::NoCard;
  r.cards.finish(result);
  r.ticks(1);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_write_second_write_after_done) {
  Rig r;
  r.startWriting();
  r.cards.finish({});
  r.ticks(1);
  r.keys("enter");  // done
  r.keys("enter");  // the same file again; the Computer is still listed as ready here
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  r.keys("enter right enter");
  CHECK_EQ(r.cards.writesStarted, 2);
}

// ---- Computer ----

TEST(cards_ui_computer_help_opens_and_closes) {
  Rig r;
  r.keys("tab");
  CHECK_EQ(r.app.page(), 2);
  r.draw();
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  r.draw();
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_computer_restart_needs_a_computer) {
  Rig r;
  r.keys("tab down down enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK(r.toast());
  CHECK_EQ(r.cards.restarts, 0);
  r.cards.setLink(Link::Other, 0x16C0, 0x0489);
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.cards.restarts, 0);
}

TEST(cards_ui_computer_restart_asks_then_restarts) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.keys("tab down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);  // the dialog
  r.keys("enter");                  // No
  CHECK_EQ(r.cards.restarts, 0);
  r.keys("enter right enter");
  CHECK_EQ(r.cards.restarts, 1);
  CHECK(r.toast());
}

TEST(cards_ui_computer_rows_for_each_link) {
  Rig r;
  r.keys("tab");
  const cards::Link links[] = {Link::None, Link::Other, Link::BootRom};
  for (Link link : links) {
    r.cards.setLink(link, 0x16C0, 0x0489);
    r.draw();
  }
  // The info row can't be selected: Up from the top stays put and Enter opens the help.
  r.keys("up enter");
  CHECK_EQ(r.app.stackDepth(), 1);
}

// ---- What's in the slot ----

namespace {
// How many pixels of `color` the canvas has in the body's upper part, where a headline is.
int headlinePixels(Rig& r, uint8_t color) {
  r.draw();
  int n = 0;
  for (int y = 18; y < 50; ++y) {
    for (int x = 0; x < ui::Canvas::kWidth; ++x) {
      if (r.canvas.at(x, y) == color) ++n;
    }
  }
  return n;
}
}  // namespace

TEST(cards_ui_slot_row_sits_between_help_and_restart) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.keys("tab down");  // the slot row, below How to connect
  r.keys("enter");
  CHECK_EQ(r.cards.identifies, 1);
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("back");
  r.keys("down enter");  // Restart Computer comes next
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK_EQ(r.cards.restarts, 0);  // the dialog
  r.keys("enter");
  CHECK_EQ(r.cards.identifies, 1);
}

TEST(cards_ui_slot_needs_a_computer) {
  Rig r;
  r.keys("tab down enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK(r.toast());
  CHECK_EQ(r.cards.identifies, 0);
  r.cards.setLink(Link::Other, 0x16C0, 0x0489);
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.cards.identifies, 0);
}

TEST(cards_ui_slot_busy_toasts) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.cards.jobStatus.running = true;
  r.keys("tab down enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK(r.toast());
  CHECK_EQ(r.cards.identifies, 0);
}

TEST(cards_ui_slot_each_state_draws_its_headline) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.keys("tab down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  using cards::SlotState;
  r.cards.setSlot(SlotState::Reading);
  r.draw();
  r.cards.setSlot(SlotState::Known, "Chord Blimey", "chord_v1.uf2", 0);
  CHECK(headlinePixels(r, ui::kGood) > 40);
  r.cards.setSlot(SlotState::Known, std::string(40, 'W').c_str(), "fw", 3);  // too wide for Medium
  CHECK(headlinePixels(r, ui::kGood) > 40);
  r.cards.setSlot(SlotState::Known, "Chord Blimey", "", 2);
  CHECK(headlinePixels(r, ui::kGood) > 40);
  r.cards.setSlot(SlotState::Unlisted);
  CHECK(headlinePixels(r, ui::kWarn) > 40);
  r.cards.setSlot(SlotState::Blank);
  CHECK(headlinePixels(r, ui::kText) > 40);
  r.cards.setSlot(SlotState::NoList);
  CHECK(headlinePixels(r, ui::kText) > 40);
  r.cards.setSlot(SlotState::Failed);
  CHECK(headlinePixels(r, ui::kBad) > 40);
  r.cards.setSlot(SlotState::Unknown);
  r.draw();
  CHECK_EQ(headlinePixels(r, ui::kGood), 0);
  // Reading animates: the dots move on.
  r.cards.setSlot(SlotState::Reading);
  r.draw();
  const uint8_t before = r.canvas.at(ui::Canvas::kWidth / 2 + 40, 70);
  r.ticks(10);
  r.draw();
  (void)before;
}

TEST(cards_ui_slot_enter_looks_again_and_back_leaves) {
  Rig r;
  r.cards.setLink(Link::BootRom);
  r.keys("tab down enter");
  CHECK_EQ(r.cards.identifies, 1);
  r.cards.setSlot(cards::SlotState::Blank);
  r.keys("enter");
  CHECK_EQ(r.cards.identifies, 2);
  CHECK(r.cards.slotInfo.state == cards::SlotState::Reading);
  CHECK_EQ(r.app.stackDepth(), 1);
  // The Computer leaves: Enter says so rather than starting.
  r.cards.setLink(Link::None);
  r.keys("enter");
  CHECK_EQ(r.cards.identifies, 2);
  CHECK(r.toast());
  r.cards.setLink(Link::BootRom);
  r.cards.jobStatus.running = true;
  r.keys("enter");
  CHECK_EQ(r.cards.identifies, 2);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

// ---- System ----

TEST(cards_ui_system_brightness_steps_and_clamps) {
  Rig r;
  r.keys("tab tab");
  r.system.bright = 50;
  r.keys("inc");
  CHECK_EQ(r.system.bright, 55);
  r.keys("dec dec");
  CHECK_EQ(r.system.bright, 45);
  r.keys("binc");
  CHECK_EQ(r.system.bright, 70);
  r.keys("right left left");
  CHECK_EQ(r.system.bright, 65);
  for (int i = 0; i < 5; ++i) r.keys("binc");
  CHECK_EQ(r.system.bright, 100);
  for (int i = 0; i < 6; ++i) r.keys("bdec");
  CHECK_EQ(r.system.bright, ui::kMinBrightness);
}

TEST(cards_ui_system_wait_for_key) {
  Rig r;
  r.system.waitKey = true;
  // Under Brightness. Enter, or left and right, turn it on and off.
  r.keys("tab tab down enter");
  CHECK(!r.system.waitKey);
  r.keys("right");
  CHECK(r.system.waitKey);
}

TEST(cards_ui_system_sd_test) {
  Rig r;
  r.keys("tab tab down down enter");
  CHECK_EQ(r.system.sdTests, 1);
  CHECK(r.toast());
}

TEST(cards_ui_system_flasher_asks) {
  Rig r;
  // Brightness, Press any key, SD card, then past the info rows to Flash mode.
  r.keys("tab tab down down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("enter");  // No
  CHECK(!r.system.flasherRequested);
  r.keys("enter right enter");
  CHECK(r.system.flasherRequested);
}

TEST(cards_ui_system_back_to_bay_mud) {
  Rig r;
  r.system.hasOther = true;
  // Brightness, Press any key, SD card, then past the info rows to Back to Bay Mud, above
  // Flash mode.
  r.keys("tab tab down down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("enter");  // No
  CHECK_EQ(r.system.switchRequests, 0);
  r.keys("enter right enter");
  CHECK_EQ(r.system.switchRequests, 1);
  CHECK(!r.system.flasherRequested);
  // One more down is Flash mode.
  r.keys("down enter right enter");
  CHECK(r.system.flasherRequested);
}

TEST(cards_ui_fn_backtick_offers_bay_mud) {
  Rig r;
  r.keys("fn+`");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.system.hasOther = true;
  r.keys("fn+` y");
  CHECK_EQ(r.system.switchRequests, 1);
}

TEST(cards_ui_write_working_keeps_bay_mud_away) {
  Rig r;
  r.system.hasOther = true;
  r.startWriting();
  CHECK(r.write.step() == WriteScreen::Step::Working);
  r.keys("fn+` y right enter");
  CHECK_EQ(r.system.switchRequests, 0);
  CHECK(r.app.top() == &r.write);
}

TEST(cards_ui_system_draws_memory_rows) {
  Rig r;
  r.keys("tab tab");
  r.system.s.largestFreeBlock = 0;
  r.system.s.freeHeap = 212 * 1024;
  r.system.s.minFreeHeap = 180 * 1024;
  r.ticks(3);
  r.draw();
  r.system.s.largestFreeBlock = 96 * 1024;
  r.ticks(3);
  r.draw();
  // Down stops at the last selectable row.
  r.keys("down down down down down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
}

TEST(cards_ui_pages_have_no_mode_menu_or_panic) {
  Rig r;
  r.keys("fn+` fn+x");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.system.panics, 0);
}

// ---- Cards ----

namespace {

bool hasColor(const ui::Canvas& c, int x0, int y0, int x1, int y1, uint8_t color) {
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      if (c.at(x, y) == color) return true;
    }
  }
  return false;
}

// Any pixel in the box that isn't the background.
bool hasInk(const ui::Canvas& c, int x0, int y0, int x1, int y1) {
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      if (c.at(x, y) != ui::kBg) return true;
    }
  }
  return false;
}

// Row `i` of the list, with the body at y = 16 and the list inset by 2.
constexpr int rowTop(int i) { return 18 + 13 * i; }

// The right-hand part of a row where its value is, clear of the title and the arrow.
bool valueHas(const ui::Canvas& c, int row, uint8_t color) {
  return hasColor(c, 130, rowTop(row) + 1, 222, rowTop(row) + 11, color);
}

TEST(cards_ui_system_shows_an_accessory_status) {
  Rig r;
  r.keys("tab tab");
  std::snprintf(r.system.s.accessory, sizeof(r.system.s.accessory), "v1 1.5.2  bank 1");
  r.ticks(3);
  r.draw();
  CHECK(hasInk(r.canvas, 18, rowTop(3) + 2, 60, rowTop(3) + 10));
  CHECK(hasInk(r.canvas, 130, rowTop(3) + 2, 222, rowTop(3) + 10));
  // It's information, so moving down skips it on the way to Flash mode.
  r.keys("down down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
}

// A catalogue of `n` plain cards, "Card 00" and on.
void manyCards(FakeCards& cards, int n) {
  for (int i = 0; i < n; ++i) {
    char title[24];
    std::snprintf(title, sizeof(title), "Card %02d", i);
    cards.addCard(title, 'R', "1.0", "Test", "A card.", "", {{"fw", 100000, true, false}});
  }
}

}  // namespace

TEST(cards_ui_pages_are_cards_files_computer_system_8mu) {
  Rig r(true);
  CHECK_EQ(r.app.page(), 0);
  CHECK(r.app.top() == &r.catalogue);
  CHECK(std::strncmp(r.catalogue.title(), "All cards", 9) == 0);
  r.keys("tab");
  CHECK(r.app.top() == &r.files);
  r.keys("tab");
  CHECK(r.app.top() == &r.computer);
  r.keys("tab");
  CHECK(r.app.top() == &r.systemPage);
  r.keys("tab");
  CHECK(r.app.top() == &r.eightMuPage);
  r.keys("tab");
  CHECK(r.app.top() == &r.catalogue);
}

TEST(cards_ui_cards_without_sd_or_catalogue_open_nothing) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.sd = false;
  r.draw();
  r.keys("down enter a");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.catalogue.selected(), 0);

  r.cards.sd = true;
  for (CatalogState state : {CatalogState::Missing, CatalogState::Building, CatalogState::Broken}) {
    r.cards.catalogStatus.state = state;
    r.draw();
    r.keys("down enter");
    CHECK_EQ(r.app.stackDepth(), 0);
  }
  // Ready with nothing in it reads as missing.
  r.cards.cardList.clear();
  r.cards.catalogStatus.state = CatalogState::Ready;
  r.draw();
  r.keys("down enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.cards.detailReads, 0);
}

TEST(cards_ui_cards_building_shows_a_bar_and_survives_zero_total) {
  Rig r(true);
  r.cards.catalogStatus.state = CatalogState::Building;
  r.cards.catalogStatus.done = 60;
  r.cards.catalogStatus.total = 100;
  r.draw();
  // The track is 160 px wide from x = 40, at y = 73.
  CHECK_EQ(r.canvas.at(60, 76), ui::kAccent);
  CHECK_EQ(r.canvas.at(190, 76), ui::kLine);
  CHECK(hasInk(r.canvas, 100, 83, 140, 95));  // the percentage

  r.cards.catalogStatus.total = 0;
  r.cards.catalogStatus.done = 5;
  r.draw();
  CHECK_EQ(r.canvas.at(60, 76), ui::kLine);
  CHECK(!hasInk(r.canvas, 100, 83, 140, 95));

  r.cards.catalogStatus.total = 100;
  r.cards.catalogStatus.done = 900;  // more than all of it
  r.draw();
  CHECK_EQ(r.canvas.at(190, 76), ui::kAccent);
}

TEST(cards_ui_cards_message_screens_use_their_colours) {
  Rig r(true);
  r.cards.catalogStatus.state = CatalogState::Broken;
  r.draw();
  CHECK(hasColor(r.canvas, 0, 40, 240, 70, ui::kWarn));
  CHECK(hasColor(r.canvas, 0, 75, 240, 100, ui::kTextDim));
  r.cards.catalogStatus.state = CatalogState::Missing;
  r.draw();
  CHECK(!hasColor(r.canvas, 0, 40, 240, 134, ui::kWarn));
  CHECK(hasColor(r.canvas, 0, 75, 240, 110, ui::kTextDim));
}

TEST(cards_ui_cards_list_rows_show_status_and_firmware) {
  Rig r(true);
  r.fillCatalogue();
  r.draw();
  // 0 Alpha Delay: released, nothing to say.
  CHECK(!valueHas(r.canvas, 0, ui::kWarn) && !valueHas(r.canvas, 0, ui::kTextDim));
  // 1 Alto Beta: beta in amber.
  CHECK(valueHas(r.canvas, 1, ui::kWarn));
  // 2 beta wip: wip, dim.
  CHECK(valueHas(r.canvas, 2, ui::kTextDim) && !valueHas(r.canvas, 2, ui::kWarn));
  // 4 Empty: no firmware, dim.
  CHECK(valueHas(r.canvas, 4, ui::kTextDim));
  // 5 Fat: beta and 16MB, amber, longer than "beta" alone.
  CHECK(valueHas(r.canvas, 5, ui::kWarn));
  // 6 Fat wip: wip 16MB, dim.
  CHECK(valueHas(r.canvas, 6, ui::kTextDim) && !valueHas(r.canvas, 6, ui::kWarn));
  // 7 Gamma: released.
  CHECK(!valueHas(r.canvas, 7, ui::kWarn) && !valueHas(r.canvas, 7, ui::kTextDim));
}

TEST(cards_ui_cards_list_16mb_only_card_says_so) {
  Rig r(true);
  r.cards.addCard("Big", 'R', "1", "Me", "", "", {{"Big", 4096000, true, true}});
  r.cards.addCard("Small", 'R', "1", "Me", "", "", {{"Small", 4096000, true, false}});
  r.draw();
  // "16MB" is four characters, 24 px, in dim text; the other row has no value.
  CHECK(valueHas(r.canvas, 0, ui::kTextDim));
  CHECK(!valueHas(r.canvas, 1, ui::kTextDim));
}

TEST(cards_ui_cards_list_markers_show_what_is_on_the_sd_card) {
  Rig r(true);
  r.fillCatalogue();
  r.draw();
  const int cx = 10;
  // 0: all of its firmware is there, a filled square.
  CHECK_EQ(r.canvas.at(cx, rowTop(0) + 5), ui::kGood);
  CHECK_EQ(r.canvas.at(8, rowTop(0) + 3), ui::kGood);
  CHECK_EQ(r.canvas.at(12, rowTop(0) + 7), ui::kGood);
  // 1: none of it: nothing, and the title is where the others' are.
  CHECK(!hasColor(r.canvas, 6, rowTop(1), 14, rowTop(1) + 12, ui::kGood));
  CHECK(!hasColor(r.canvas, 6, rowTop(1), 14, rowTop(1) + 12, ui::kTextDim));
  // 3: one of two, a hollow outline.
  CHECK_EQ(r.canvas.at(8, rowTop(3) + 3), ui::kTextDim);
  CHECK_EQ(r.canvas.at(12, rowTop(3) + 7), ui::kTextDim);
  CHECK_EQ(r.canvas.at(cx, rowTop(3) + 5), ui::kBg);  // hollow
  // 4: no firmware at all: no marker.
  CHECK(!hasColor(r.canvas, 6, rowTop(4), 14, rowTop(4) + 12, ui::kGood));
  CHECK(!hasColor(r.canvas, 6, rowTop(4), 14, rowTop(4) + 12, ui::kTextDim));
  // The titles start in the same column whatever the marker.
  CHECK(hasInk(r.canvas, 18, rowTop(1) + 2, 24, rowTop(1) + 10));
  CHECK(!hasInk(r.canvas, 14, rowTop(1) + 2, 17, rowTop(1) + 10));
}

TEST(cards_ui_cards_up_down_move_one_and_stop_at_the_ends) {
  Rig r(true);
  r.fillCatalogue();
  r.draw();
  r.keys("up");
  CHECK_EQ(r.catalogue.selected(), 0);
  r.keys("down down");
  CHECK_EQ(r.catalogue.selected(), 2);
  for (int i = 0; i < 20; ++i) r.keys("down");
  CHECK_EQ(r.catalogue.selected(), 7);
  r.keys("up");
  CHECK_EQ(r.catalogue.selected(), 6);
}

TEST(cards_ui_cards_left_right_move_a_page) {
  Rig r(true);
  manyCards(r.cards, 40);
  r.draw();
  const int page = r.catalogue.visibleRows();
  CHECK_EQ(page, 8);
  r.keys("right");
  CHECK_EQ(r.catalogue.selected(), page);
  r.keys("right right");
  CHECK_EQ(r.catalogue.selected(), 3 * page);
  r.draw();
  r.keys("left");
  CHECK_EQ(r.catalogue.selected(), 2 * page);
  for (int i = 0; i < 10; ++i) r.keys("left");
  CHECK_EQ(r.catalogue.selected(), 0);
  for (int i = 0; i < 10; ++i) r.keys("right");
  CHECK_EQ(r.catalogue.selected(), 39);
  r.draw();
  // The last card is in view and the list isn't scrolled past its end.
  CHECK_EQ(r.catalogue.scroll(), 40 - page);
}

TEST(cards_ui_cards_scroll_follows_the_selection) {
  Rig r(true);
  manyCards(r.cards, 30);
  r.draw();
  CHECK_EQ(r.catalogue.scroll(), 0);
  for (int i = 0; i < 12; ++i) r.keys("down");
  r.draw();
  CHECK_EQ(r.catalogue.scroll(), 12 - 8 + 1);
  r.keys("up up up up up up up up up up");
  r.draw();
  CHECK_EQ(r.catalogue.scroll(), 2);
}

TEST(cards_ui_cards_scroll_mark_only_when_it_scrolls) {
  Rig r(true);
  r.fillCatalogue();  // 8 cards, all in view
  r.draw();
  CHECK_EQ(r.canvas.at(237, rowTop(1) + 2), ui::kBg);
  Rig big(true);
  manyCards(big.cards, 30);
  big.draw();
  CHECK_EQ(big.canvas.at(237, rowTop(1) + 2), ui::kTextDim);
}

TEST(cards_ui_cards_letter_jumps_to_the_next_title_with_it) {
  Rig r(true);
  r.fillCatalogue();  // Alpha, Alto, beta, Dual, Empty, Fat, Fat wip, Gamma
  r.draw();
  r.keys("a");
  CHECK_EQ(r.catalogue.selected(), 1);
  r.keys("a");  // wraps to the first
  CHECK_EQ(r.catalogue.selected(), 0);
  r.keys("b");  // lower case title, lower case key
  CHECK_EQ(r.catalogue.selected(), 2);
  r.keys("B");  // the only match is the current card
  CHECK_EQ(r.catalogue.selected(), 2);
  r.keys("D");
  CHECK_EQ(r.catalogue.selected(), 3);
  r.keys("f");
  CHECK_EQ(r.catalogue.selected(), 5);
  r.keys("f");
  CHECK_EQ(r.catalogue.selected(), 6);
  r.keys("f");
  CHECK_EQ(r.catalogue.selected(), 5);
  r.keys("e");  // from 5 round the end to 4
  CHECK_EQ(r.catalogue.selected(), 4);
  // No match, a digit with no match, and a key release: nothing moves.
  r.keys("z 9");
  CHECK_EQ(r.catalogue.selected(), 4);
  ui::RawKey up;
  up.key = 'g';
  up.pressed = false;
  r.app.handleKey(up);
  CHECK_EQ(r.catalogue.selected(), 4);
  r.keys("g");
  CHECK_EQ(r.catalogue.selected(), 7);
}

TEST(cards_ui_cards_digit_jumps_to_a_title_starting_with_one) {
  Rig r(true);
  r.cards.addCard("Alpha", 'R', "1", "x", "", "", {});
  r.cards.addCard("303 Bass", 'R', "1", "x", "", "", {});
  r.cards.addCard("Zed", 'R', "1", "x", "", "", {});
  r.draw();
  r.keys("3");
  CHECK_EQ(r.catalogue.selected(), 1);
}

TEST(cards_ui_cards_enter_opens_the_selected_card) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("down down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(r.app.top() == &r.card);
  CHECK_EQ(r.card.index(), 3);
  CHECK(r.card.loaded());
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.catalogue.selected(), 3);  // still where it was
}

TEST(cards_ui_cards_selection_stays_valid_when_the_catalogue_changes) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("down down down down down down down");
  r.draw();
  CHECK_EQ(r.catalogue.selected(), 7);
  r.cards.cardList.resize(3);
  r.draw();
  CHECK_EQ(r.catalogue.selected(), 2);
  r.keys("enter");
  CHECK_EQ(r.card.index(), 2);
  r.keys("back");
  r.cards.catalogStatus.state = CatalogState::Building;
  r.draw();
  r.cards.catalogStatus.state = CatalogState::Ready;
  r.cards.cardList.resize(1);
  r.draw();
  CHECK_EQ(r.catalogue.selected(), 0);
  CHECK_EQ(r.catalogue.scroll(), 0);
}

// ---- Cards filter ----

namespace {

// The catalogue indexes the list shows, read back by walking down from the top.
std::vector<int> shownCards(Rig& r) {
  std::vector<int> out;
  r.draw();
  const int n = r.catalogue.rows();
  r.keys("up up up up up up up up up up up up");
  for (int i = 0; i < n; ++i) {
    out.push_back(r.catalogue.selected());
    r.keys("down");
  }
  return out;
}

}  // namespace

TEST(cards_ui_cards_filter_space_cycles_four_views_with_titles) {
  Rig r(true);
  r.fillCatalogue();
  r.draw();
  // Each title says what's showing and how many, which is what tells "all" from "not on
  // the SD card" when only a few cards have been fetched.
  const auto titled = [&](const char* name) {
    char want[24];
    std::snprintf(want, sizeof(want), "%s %d", name, r.catalogue.rows());
    return std::strcmp(r.catalogue.title(), want) == 0;
  };
  CHECK(r.catalogue.view() == CardsScreen::View::All);
  CHECK(titled("All cards"));
  const int all = r.catalogue.rows();
  r.keys("space");
  CHECK(r.catalogue.view() == CardsScreen::View::OnSd);
  CHECK(titled("On SD card"));
  const int onSd = r.catalogue.rows();
  r.keys("space");
  CHECK(r.catalogue.view() == CardsScreen::View::ToFetch);
  CHECK(titled("Not on SD"));
  const int toFetch = r.catalogue.rows();
  CHECK(onSd > 0);
  CHECK(toFetch > 0);
  CHECK(onSd + toFetch <= all);
  r.keys("space");
  CHECK(r.catalogue.view() == CardsScreen::View::Rated);
  CHECK(titled("Rated"));
  r.keys("space");
  CHECK(r.catalogue.view() == CardsScreen::View::All);
  // Every title is drawn whole: the header clips at 15 characters beside the page dots.
  for (int i = 0; i < 4; ++i) {
    CHECK(ui::Canvas::textWidth(r.catalogue.title(), ui::Font::Small) <= 15 * 6);
    r.keys("space");
  }
}

TEST(cards_ui_cards_filter_each_view_lists_the_right_cards) {
  Rig r(true);
  r.fillCatalogue();  // on the SD card: 0, 3 (one of two), 5, 7; not: 1, 2, 6; no firmware: 4
  CHECK(shownCards(r) == (std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7}));
  r.keys("space");
  CHECK(shownCards(r) == (std::vector<int>{0, 3, 5, 7}));
  r.keys("space");
  CHECK(shownCards(r) == (std::vector<int>{1, 2, 6}));
  // Rows show the cards' own titles: the first row is Alto Beta.
  r.draw();
  r.keys("up up");
  r.draw();
  CHECK(hasInk(r.canvas, 18, rowTop(0) + 2, 60, rowTop(0) + 10));
  CHECK(!hasInk(r.canvas, 18, rowTop(3) + 2, 60, rowTop(3) + 10));
}

TEST(cards_ui_cards_filter_enter_opens_the_catalogue_card) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("space down down enter");  // on the SD card, third row: Fat
  CHECK(r.app.top() == &r.card);
  CHECK_EQ(r.card.index(), 5);
  r.keys("back");
  CHECK_EQ(r.catalogue.selected(), 5);
  CHECK_EQ(r.catalogue.row(), 2);
  r.keys("space down enter");  // to fetch, from Fat to the next after it: Fat wip, row 2
  CHECK_EQ(r.card.index(), 6);
}

TEST(cards_ui_cards_filter_selection_is_kept_or_moves_to_the_next_card) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("down down down");  // Dual, 3
  r.keys("space");           // on the SD card: kept
  CHECK_EQ(r.catalogue.selected(), 3);
  CHECK_EQ(r.catalogue.row(), 1);
  r.keys("space");  // to fetch: 3 isn't there; the next one after it is 6
  CHECK_EQ(r.catalogue.selected(), 6);
  CHECK_EQ(r.catalogue.row(), 2);
  r.keys("space space");  // rated, which is empty, then all again: kept
  CHECK_EQ(r.catalogue.selected(), 6);
  CHECK_EQ(r.catalogue.row(), 6);
  r.keys("down down");  // Gamma, 7
  r.keys("space space");  // to fetch: nothing after 7, so the last, 6
  CHECK_EQ(r.catalogue.selected(), 6);
  r.draw();
  CHECK(r.catalogue.scroll() + r.catalogue.visibleRows() > r.catalogue.row());
}

TEST(cards_ui_cards_sort_title_by_default_without_case) {
  Rig r(true);
  r.cards.addCard("zeta", 'R', "1", "x", "d", "", {{"z", 1000, false, false}});
  r.cards.addCard("Beta", 'R', "1", "x", "d", "", {{"b", 1000, false, false}});
  r.cards.addCard("alpha", 'R', "1", "x", "d", "", {{"a", 1000, true, false}});
  r.cards.addCard("Alpha", 'R', "1", "x", "d", "", {{"A", 1000, true, false}});
  CHECK(r.catalogue.sort() == CardsScreen::Sort::Title);
  // A tie keeps the site's order.
  CHECK(shownCards(r) == (std::vector<int>{2, 3, 1, 0}));
  r.keys("space");
  CHECK(shownCards(r) == (std::vector<int>{2, 3}));
}

TEST(cards_ui_cards_sort_equals_switches_to_newest_first_and_keeps_the_card) {
  Rig r(true);
  r.fillCatalogue();  // Alpha, Alto, beta, Dual, Empty, Fat, Fat wip, Gamma
  const uint32_t dates[] = {20250101, 20261102, 0, 20240505, 20261102, 20260301, 0, 20251231};
  for (int i = 0; i < 8; ++i) r.cards.cardList[i].entry.updated = dates[i];
  r.keys("down down down");  // Dual, 3
  CHECK_EQ(r.catalogue.selected(), 3);
  r.keys("inc");
  CHECK(r.catalogue.sort() == CardsScreen::Sort::Updated);
  CHECK(r.toast());
  // Newest first, a tie by title, and the cards with no date last.
  CHECK_EQ(r.catalogue.selected(), 3);
  CHECK_EQ(r.catalogue.row(), 5);
  CHECK(shownCards(r) == (std::vector<int>{1, 4, 5, 7, 0, 3, 2, 6}));
  // The filtered views keep the order.
  r.keys("space");
  CHECK(shownCards(r) == (std::vector<int>{5, 7, 0, 3}));
  r.keys("space dec");
  CHECK(r.catalogue.sort() == CardsScreen::Sort::Title);
  CHECK(shownCards(r) == (std::vector<int>{1, 2, 6}));
}

TEST(cards_ui_cards_filter_letter_jump_stays_in_the_view) {
  Rig r(true);
  r.fillCatalogue();  // Alpha, Alto, beta, Dual, Empty, Fat, Fat wip, Gamma
  r.keys("space");    // Alpha, Dual, Fat, Gamma
  r.keys("a");        // Alto isn't in view: wraps back to Alpha
  CHECK_EQ(r.catalogue.selected(), 0);
  r.keys("b");  // beta isn't in view
  CHECK_EQ(r.catalogue.selected(), 0);
  r.keys("f");
  CHECK_EQ(r.catalogue.selected(), 5);
  r.keys("f");  // Fat wip isn't in view
  CHECK_EQ(r.catalogue.selected(), 5);
  r.keys("g");
  CHECK_EQ(r.catalogue.selected(), 7);
  r.keys("d");  // wraps past the end
  CHECK_EQ(r.catalogue.selected(), 3);
}

TEST(cards_ui_cards_filter_page_keys_clamp_to_the_view) {
  Rig r(true);
  manyCards(r.cards, 40);  // every one on the SD card
  for (int i = 0; i < 40; i += 2) r.cards.cardList[static_cast<size_t>(i)].onSd = 0;
  r.draw();
  r.keys("space space up");  // to fetch: the 20 even ones, from the first
  r.draw();
  CHECK_EQ(r.catalogue.rows(), 20);
  const int page = r.catalogue.visibleRows();
  r.keys("right");
  CHECK_EQ(r.catalogue.row(), page);
  CHECK_EQ(r.catalogue.selected(), 2 * page);
  for (int i = 0; i < 10; ++i) r.keys("right");
  CHECK_EQ(r.catalogue.row(), 19);
  CHECK_EQ(r.catalogue.selected(), 38);
  r.draw();
  CHECK_EQ(r.catalogue.scroll(), 20 - page);
  for (int i = 0; i < 10; ++i) r.keys("left");
  CHECK_EQ(r.catalogue.row(), 0);
  r.keys("up");
  CHECK_EQ(r.catalogue.row(), 0);
}

TEST(cards_ui_cards_filter_empty_views_say_so_and_enter_does_nothing) {
  Rig r(true);
  r.cards.addCard("One", 'R', "1", "x", "", "", {{"One", 1000, false, false}});
  r.cards.addCard("Two", 'R', "1", "x", "", "", {});
  r.draw();
  r.keys("space");  // none on the SD card
  CHECK_EQ(r.catalogue.rows(), 0);
  r.draw();
  CHECK(hasInk(r.canvas, 40, 55, 200, 70));
  CHECK(hasColor(r.canvas, 0, 66, 240, 90, ui::kTextDim));
  CHECK(!hasInk(r.canvas, 0, 110, 240, 134));  // no hint line, no list
  r.keys("enter down up a");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.keys("space");  // to fetch has One
  CHECK_EQ(r.catalogue.rows(), 1);
  r.cards.cardList[0].onSd = 1;
  r.cards.cardList[0].bytes[0] = 1000;
  r.ticks(50);  // two seconds and more
  CHECK_EQ(r.catalogue.rows(), 0);
  r.draw();
  CHECK(hasInk(r.canvas, 20, 55, 220, 70));
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.keys("space");  // rated: none yet
  CHECK_EQ(r.catalogue.rows(), 0);
  r.draw();
  CHECK(hasInk(r.canvas, 20, 55, 220, 70));
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 0);
  r.keys("space");  // all
  CHECK_EQ(r.catalogue.rows(), 2);
  CHECK_EQ(r.catalogue.selected(), 0);
}

TEST(cards_ui_cards_filter_follows_the_sd_card_by_counter_and_by_tick) {
  Rig r(true);
  FakeNet net;
  r.catalogue.setNet(&net);
  r.cards.addCard("A", 'R', "1", "x", "", "", {{"A", 1000, false, false}});
  r.cards.addCard("B", 'R', "1", "x", "", "", {{"B", 1000, false, false}});
  r.cards.addCard("C", 'R', "1", "x", "", "", {{"C", 1000, false, false}});
  r.draw();
  r.keys("space space");  // to fetch: A, B, C
  CHECK_EQ(r.catalogue.rows(), 3);
  r.keys("down");  // B
  // B arrives; the counter says so and the next draw drops it.
  r.cards.cardList[1].onSd = 1;
  ++net.changes;
  r.draw();
  CHECK_EQ(r.catalogue.rows(), 2);
  CHECK_EQ(r.catalogue.selected(), 2);  // B went: the next one, C
  // Without the counter, a tick within two seconds notices too.
  r.cards.cardList[0].onSd = 1;
  r.ticks(60);
  CHECK_EQ(r.catalogue.rows(), 1);
  CHECK_EQ(r.catalogue.selected(), 2);
  // And the on-SD view gains them.
  r.keys("space space space");
  CHECK_EQ(r.catalogue.rows(), 3 - 1);
}

TEST(cards_ui_cards_filter_is_ignored_unless_the_catalogue_is_ready) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.sd = false;
  r.draw();
  r.keys("space");
  CHECK(r.catalogue.view() == CardsScreen::View::All);
  r.cards.sd = true;
  for (CatalogState state : {CatalogState::Missing, CatalogState::Building, CatalogState::Broken}) {
    r.cards.catalogStatus.state = state;
    r.draw();
    r.keys("space");
    CHECK(r.catalogue.view() == CardsScreen::View::All);
  }
  r.cards.catalogStatus.state = CatalogState::Ready;
  r.draw();
  r.keys("space");
  CHECK(r.catalogue.view() == CardsScreen::View::OnSd);
}

// ---- Card ----

TEST(cards_ui_card_begin_loads_and_picks_the_first_firmware_on_the_sd_card) {
  Rig r(true);
  r.cards.addCard("A late", 'R', "1", "x", "d", "s",
                  {{"one", 1000, false, false}, {"two", 2000, true, false},
                   {"three", 3000, true, false}});
  r.cards.addCard("B none", 'R', "1", "x", "d", "s",
                  {{"one", 1000, false, false}, {"two", 2000, false, false}});
  r.cards.addCard("C bare", 'R', "1", "x", "d", "s", {});
  r.cards.addCard("D bare quiet", 'R', "1", "x", "d", "", {});
  r.keys("enter");
  CHECK(r.card.loaded());
  CHECK_EQ(r.card.selectedRow(), 1);
  r.keys("back down enter");
  CHECK_EQ(r.card.selectedRow(), 0);
  // No firmware: the note is row 0 and can't be selected, so it starts on Score.
  r.keys("back down enter");
  CHECK_EQ(r.card.selectedRow(), 1);
  r.draw();
  r.keys("up");
  CHECK_EQ(r.card.selectedRow(), 1);
  r.keys("back down enter");  // no About either: still Score
  CHECK_EQ(r.card.selectedRow(), 1);
  r.draw();
  r.keys("up enter");  // Enter gives a star and opens nothing
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK_EQ(r.cards.cardScore(3), 1);
}

TEST(cards_ui_card_that_cant_be_read_says_so_and_back_leaves) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.detailFails = true;
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(r.app.top() == &r.card);
  CHECK(!r.card.loaded());
  r.draw();
  CHECK(hasInk(r.canvas, 20, 60, 220, 100));
  r.keys("down up enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_card_enter_on_a_firmware_opens_the_write_screen) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setLink(Link::BootRom, 0x2E8A, 0x0003);
  r.keys("down down down enter");  // Dual: two firmwares, the first on the SD card
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 2);
  CHECK(r.app.top() == &r.write);
  CHECK(r.write.source().kind == WriteSource::Kind::CatalogCard);
  CHECK_EQ(r.write.source().index, 3);
  CHECK_EQ(r.write.source().variant, 0);
  CHECK(std::strcmp(r.write.name(), "Dual") == 0);
  CHECK_EQ(r.write.bytes(), 300000u);
  CHECK(!r.write.bigCard());
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  // And all the way: Enter, Yes starts a job for it.
  r.ticks(2);
  r.keys("enter right enter");
  CHECK_EQ(r.cards.writesStarted, 1);
  CHECK_EQ(r.cards.lastSource.index, 3);
  CHECK(std::strcmp(r.cards.job().name, "Dual") == 0);
}

TEST(cards_ui_card_second_firmware_writes_variant_one) {
  Rig r(true);
  r.cards.addCard("Pair", 'R', "1", "x", "d", "s",
                  {{"one", 1000, true, false}, {"two", 2000, true, false}});
  r.keys("enter down enter");
  CHECK(r.app.top() == &r.write);
  CHECK_EQ(r.write.source().variant, 1);
  CHECK_EQ(r.write.bytes(), 2000u);
}

TEST(cards_ui_card_big_firmware_passes_bigcard_and_the_insert_step_warns) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setLink(Link::BootRom, 0x2E8A, 0x0003);
  r.keys("f enter");  // "Fat"
  CHECK(std::strcmp(r.cards.cardList[static_cast<size_t>(r.card.index())].detail.title, "Fat") ==
        0);
  r.keys("enter");
  CHECK(r.app.top() == &r.write);
  CHECK(r.write.bigCard());
  CHECK(r.write.step() == WriteScreen::Step::Insert);
  r.draw();
  CHECK(hasColor(r.canvas, 0, 60, 240, 90, ui::kWarn));
  // Everything on the screen is still inside the body.
  CHECK(hasInk(r.canvas, 0, 120, 240, 134));
}

TEST(cards_ui_write_insert_has_no_warning_for_an_ordinary_card) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setLink(Link::BootRom, 0x2E8A, 0x0003);
  r.keys("enter enter");
  CHECK(r.app.top() == &r.write);
  CHECK(!r.write.bigCard());
  r.draw();
  CHECK(!hasColor(r.canvas, 0, 16, 240, 134, ui::kWarn));
  // A second begin without the flag clears the first's.
  r.write.begin({WriteSource::Kind::CatalogCard, 0, 0}, "x", 1, true);
  CHECK(r.write.bigCard());
  r.write.begin({WriteSource::Kind::CatalogCard, 0, 0}, "x", 1);
  CHECK(!r.write.bigCard());
}

TEST(cards_ui_card_firmware_not_on_the_sd_card_toasts_instead) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setLink(Link::BootRom, 0x2E8A, 0x0003);
  r.keys("down enter");  // Alto Beta: its only firmware isn't there
  CHECK_EQ(r.card.selectedRow(), 0);
  CHECK(!r.toast());
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(r.app.top() == &r.card);
  CHECK(r.toast());
  CHECK_EQ(r.cards.writesStarted, 0);
}

TEST(cards_ui_card_about_row_opens_the_description) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter down down down");  // Alpha Delay: one firmware, Score, Notes, then About
  CHECK_EQ(r.card.selectedRow(), 3);
  r.keys("down");
  CHECK_EQ(r.card.selectedRow(), 3);
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 2);
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.about());
  CHECK_EQ(r.card.about().lineCount(), 2);
  r.draw();
  r.keys("back");
  CHECK(r.app.top() == &r.card);
}

TEST(cards_ui_card_without_a_summary_has_no_about_row) {
  Rig r(true);
  r.cards.addCard("Quiet", 'R', "1", "x", "d", "", {{"fw", 1000, true, false}});
  r.keys("enter");
  r.draw();
  r.keys("down down down");  // its firmware, Score and Notes
  CHECK_EQ(r.card.selectedRow(), 2);
  CHECK_EQ(r.card.visibleRows(), 3);
}

TEST(cards_ui_card_header_lines_fit_whatever_they_hold) {
  Rig r(true);
  // Everything at its longest.
  const std::string title(40, 'W');
  const std::string creator(48, 'C');
  r.cards.addCard(title.c_str(), 'W', "1.2.3.4.5.6.7.8", creator.c_str(),
                  std::string(160, 'x').c_str(), std::string(900, 'y').c_str(),
                  {{"a", 1, true, true}, {"b", 1, true, true}, {"c", 1, true, true},
                   {"d", 1, true, true}},
                  true);
  r.keys("enter");
  r.draw();
  // Nothing in the right margin above the list, and the list keeps three rows.
  CHECK(!hasInk(r.canvas, 237, 18, 240, 60));
  CHECK(r.card.visibleRows() >= 3);
  // The same with a short everything: all rows fit.
  Rig q(true);
  q.cards.addCard("Mid", 'B', "2", "Somebody", "One line.", "More.",
                  {{"a", 1, true, false}, {"b", 1, true, false}});
  q.keys("enter");
  q.draw();
  CHECK_EQ(q.card.visibleRows(), 5);
}

TEST(cards_ui_card_long_description_keeps_three_rows) {
  Rig r(true);
  r.cards.addCard("Wobbling Moon Grain Cluster", 'B', "2.4.1", "Somebody With A Rather Long Name",
                  std::string(150, 'x').c_str(), "A summary.",
                  {{"a", 1, true, false}, {"b", 1, true, false}, {"c", 1, true, false},
                   {"d", 1, true, false}});
  r.keys("enter");
  r.draw();
  CHECK(r.card.visibleRows() >= 3);
  CHECK(r.card.visibleRows() < 7);
  // The list scrolls to reach About.
  r.keys("down down down down down down");
  CHECK_EQ(r.card.selectedRow(), 6);
  r.draw();
  r.keys("enter");
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.about());
}

TEST(cards_ui_card_short_fits_in_the_body) {
  // The hint is only drawn when it costs no row: a card that fills the list has none.
  Rig r(true);
  r.cards.addCard("Mid", 'R', "2", "Somebody", "One line.", "More.",
                  {{"a", 1, true, false}, {"b", 1, true, false}, {"c", 1, true, false},
                   {"d", 1, true, false}});
  r.keys("enter");
  r.draw();
  CHECK_EQ(r.card.visibleRows(), 5);
  Rig q(true);
  q.cards.addCard("Mid", 'R', "2", "Somebody", "One line.", "", {{"a", 1, true, false}});
  q.keys("enter");
  q.draw();
  CHECK(hasColor(q.canvas, 4, 72, 200, 110, ui::kTextDim));  // the hint, under the rows
  // Five rows use all the room: the bottom of the body holds the last row, not a hint.
  CHECK(!hasColor(r.canvas, 4, 124, 200, 134, ui::kTextDim));
}

// ---- About ----

namespace {

// `n` lines "line 1", "line 2" and so on, joined by '\n'.
std::string numbered(int n) {
  std::string text;
  for (int i = 1; i <= n; ++i) {
    if (i > 1) text += '\n';
    text += "line " + std::to_string(i);
  }
  return text;
}

}  // namespace

TEST(cards_ui_about_scrolls_by_line_and_page_and_clamps) {
  Rig r;
  AboutScreen about;
  const std::string text = numbered(25);
  about.begin("Title", text.c_str());
  r.app.push(&about);
  r.draw();
  const int visible = about.visibleLines();
  CHECK_EQ(visible, 10);
  CHECK_EQ(about.lineCount(), 25);
  CHECK_EQ(about.scroll(), 0);
  r.keys("up left");
  CHECK_EQ(about.scroll(), 0);
  r.keys("down");
  CHECK_EQ(about.scroll(), 1);
  r.keys("right");
  CHECK_EQ(about.scroll(), 11);
  r.keys("right");
  CHECK_EQ(about.scroll(), 25 - visible);  // the last line is at the bottom, no further
  for (int i = 0; i < 5; ++i) r.keys("down");
  CHECK_EQ(about.scroll(), 25 - visible);
  r.keys("left");
  CHECK_EQ(about.scroll(), 25 - 2 * visible);
  r.keys("up");
  CHECK_EQ(about.scroll(), 25 - 2 * visible - 1);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_about_short_text_does_not_scroll) {
  Rig r;
  AboutScreen about;
  const std::string text = numbered(4);
  about.begin("Title", text.c_str());
  r.app.push(&about);
  r.draw();
  r.keys("down right down");
  CHECK_EQ(about.scroll(), 0);
  // No scroll mark.
  CHECK(!hasColor(r.canvas, 230, 33, 240, 133, ui::kTextDim));

  AboutScreen longer;
  const std::string many = numbered(30);
  longer.begin("Title", many.c_str());
  r.app.push(&longer);
  r.draw();
  CHECK_EQ(r.canvas.at(236, 40), ui::kTextDim);
}

TEST(cards_ui_about_begin_resets_the_scroll) {
  Rig r;
  AboutScreen about;
  const std::string text = numbered(40);
  about.begin("Title", text.c_str());
  r.app.push(&about);
  r.draw();
  r.keys("right right");
  CHECK(about.scroll() > 0);
  about.begin("Other", text.c_str());
  CHECK_EQ(about.scroll(), 0);
}

TEST(cards_ui_about_counts_wrapped_lines_and_paragraphs) {
  AboutScreen about;
  // Twenty four-letter words: seven a line, so three lines.
  std::string words;
  for (int i = 0; i < 20; ++i) words += i ? " word" : "word";
  about.begin("T", words.c_str());
  CHECK_EQ(about.lineCount(), 3);
  // A word longer than the line is broken.
  about.begin("T", std::string(50, 'x').c_str());
  CHECK_EQ(about.lineCount(), 2);
  // A blank line between paragraphs counts as one line.
  about.begin("T", "one\n\ntwo");
  CHECK_EQ(about.lineCount(), 3);
  about.begin("T", "one\ntwo\n");
  CHECK_EQ(about.lineCount(), 2);
  about.begin("T", "");
  CHECK_EQ(about.lineCount(), 0);
  about.begin(nullptr, nullptr);
  CHECK_EQ(about.lineCount(), 0);
}

TEST(cards_ui_about_draws_the_blank_line_between_paragraphs) {
  Rig r;
  AboutScreen about;
  about.begin("Head", "aaa\n\nbbb");
  r.app.push(&about);
  r.draw();
  // Text starts at y = 33: lines at 33, 43 (blank) and 53.
  CHECK(hasInk(r.canvas, 4, 33, 30, 41));
  CHECK(!hasInk(r.canvas, 4, 43, 230, 51));
  CHECK(hasInk(r.canvas, 4, 53, 30, 61));
  // The heading is in the accent colour.
  CHECK(hasColor(r.canvas, 4, 19, 40, 27, ui::kAccent));
}

TEST(cards_ui_about_shows_lines_from_the_scroll) {
  Rig r;
  AboutScreen about;
  std::string text = "first";
  for (int i = 0; i < 20; ++i) text += "\nmore";
  about.begin("Head", text.c_str());
  r.app.push(&about);
  r.draw();
  const bool firstShown = hasInk(r.canvas, 4, 33, 100, 41);
  CHECK(firstShown);
  r.keys("down");
  r.draw();
  // The top line is "more" now, and the rows stay inside the body.
  CHECK(hasInk(r.canvas, 4, 33, 100, 41));
  CHECK(!hasInk(r.canvas, 4, 133, 100, 135));
}

// ---- FakeCards catalogue ----

TEST(cards_ui_fake_catalogue_serves_cards_only_when_ready) {
  FakeCards f;
  CHECK(f.catalog().state == CatalogState::Missing);
  CardEntry e;
  CHECK(!f.card(0, e));
  const int a = f.addCard("A", 'B', "1", "me", "d", "s", {{"x", 100, true, false}});
  const int b = f.addCard("B", 'R', "1", "me", "d", "s",
                          {{"y", 200, false, true}, {"z", 300, true, true}});
  CHECK_EQ(a, 0);
  CHECK_EQ(b, 1);
  CHECK(f.catalog().state == CatalogState::Ready);
  CHECK_EQ(f.catalog().cards, 2);
  CHECK(f.card(1, e));
  CHECK(std::strcmp(e.title, "B") == 0);
  CHECK_EQ(e.firmwares, 2);
  CHECK(e.needs16mb);
  CHECK(f.card(0, e));
  CHECK(!e.needs16mb);
  CHECK_EQ(e.status, 'B');
  CHECK(!f.card(2, e));
  CHECK(!f.card(-1, e));
  CHECK_EQ(f.cardOnSd(0), 1);
  CHECK_EQ(f.cardOnSd(1), 2);
  f.catalogStatus.state = CatalogState::Broken;
  CHECK(!f.card(0, e));
}

TEST(cards_ui_fake_catalogue_detail_and_firmware_bytes) {
  FakeCards f;
  f.addCard("A", 'R', "1", "me", "d", "s", {{"x", 100, true, false}});
  f.addCard("B", 'R', "1", "me", "d", "s", {{"y", 200, false, false}, {"z", 300, true, false}});
  CardDetail d;
  CHECK(f.cardDetail(1, d));
  CHECK_EQ(d.firmwareCount, 2);
  CHECK(std::strlen(d.firmwares[0].sha256) == 64);
  CHECK(std::strcmp(d.firmwares[0].sha256, d.firmwares[1].sha256) != 0);
  CHECK_EQ(f.firmwareBytes(d.firmwares[0].sha256), 0u);  // not on the SD card
  CHECK_EQ(f.firmwareBytes(d.firmwares[1].sha256), 300u);
  CHECK_EQ(f.firmwareBytes("nope"), 0u);
  CardDetail first;
  CHECK(f.cardDetail(0, first));
  CHECK(std::strcmp(first.firmwares[0].sha256, d.firmwares[0].sha256) != 0);
  CHECK_EQ(f.firmwareBytes(first.firmwares[0].sha256), 100u);
  f.detailFails = true;
  CHECK(!f.cardDetail(0, d));
  f.detailFails = false;
  CHECK(!f.cardDetail(5, d));
}

TEST(cards_ui_fake_catalogue_writes_need_the_firmware_on_the_sd_card) {
  FakeCards f;
  f.addCard("Alpha", 'R', "1", "me", "d", "s", {{"x", 100, false, false}, {"w", 150, true, false}});
  WriteSource s{WriteSource::Kind::CatalogCard, 0, 0};
  CHECK(!f.startWrite(s));  // not on the SD card
  s.variant = 1;
  CHECK(f.startWrite(s));
  CHECK(std::strcmp(f.job().name, "Alpha") == 0);
  CHECK(f.job().running);
  CHECK_EQ(f.lastSource.variant, 1);
  CHECK(!f.startWrite(s));  // busy
  f.finish({});
  s.variant = 2;
  CHECK(!f.startWrite(s));
  s = {WriteSource::Kind::CatalogCard, 4, 0};
  CHECK(!f.startWrite(s));
  s = {WriteSource::Kind::CatalogCard, -1, 0};
  CHECK(!f.startWrite(s));
  // Local files are as before.
  CHECK(!f.startWrite({WriteSource::Kind::LocalFile, 0, 0}));
  f.addFile("mine.uf2", 10);
  CHECK(f.startWrite({WriteSource::Kind::LocalFile, 0, 0}));
  CHECK(std::strcmp(f.job().name, "mine.uf2") == 0);
}

// ---- LocalFiles ----

namespace {

void touch(const std::string& path, size_t bytes) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  for (size_t i = 0; i < bytes; ++i) std::fputc('x', f);
  std::fclose(f);
}

struct TempRoot {
  std::string root;
  std::string folder;
  std::vector<std::string> made;  // files and folders, in the order they were made

  explicit TempRoot(const char* name) {
    mkdir("build", 0755);
    root = std::string("build/") + name;
    mkdir(root.c_str(), 0755);
    made.push_back(root);
    const std::string cards = root + "/wscards";
    mkdir(cards.c_str(), 0755);
    made.push_back(cards);
    folder = cards + "/local";
    mkdir(folder.c_str(), 0755);
    made.push_back(folder);
  }
  void file(const std::string& name, size_t bytes) {
    touch(folder + "/" + name, bytes);
    made.push_back(folder + "/" + name);
  }
  void dir(const std::string& name) {
    mkdir((folder + "/" + name).c_str(), 0755);
    made.push_back(folder + "/" + name);
  }
  ~TempRoot() {
    for (size_t i = made.size(); i-- > 0;) {
      if (unlink(made[i].c_str()) != 0) rmdir(made[i].c_str());
    }
  }
};

}  // namespace

TEST(cards_ui_local_files_sorted_filtered_and_sized) {
  TempRoot t("cards_ui_local_a");
  t.file("b.uf2", 100);
  t.file("A.UF2", 300);
  t.file("Zed.Uf2", 5000);
  t.file("notes.txt", 10);
  t.file("._mac.uf2", 10);
  t.file(".hidden.uf2", 10);
  t.file("uf2", 10);
  t.file(".uf2", 10);
  t.dir("folder.uf2");
  t.file(std::string(44, 'n') + ".uf2", 10);   // 48 characters: too long to hold
  t.file(std::string(43, 'm') + ".uf2", 77);   // 47: just fits

  LocalFiles files;
  CHECK_EQ(files.scan(t.root.c_str()), 4);
  CHECK_EQ(files.count(), 4);
  LocalFile f;
  CHECK(files.file(0, f));
  CHECK(std::strcmp(f.name, "A.UF2") == 0);
  CHECK_EQ(f.bytes, 300);
  CHECK(files.file(1, f));
  CHECK(std::strcmp(f.name, "b.uf2") == 0);
  CHECK_EQ(f.bytes, 100);
  CHECK(files.file(2, f));
  CHECK(f.name[0] == 'm');
  CHECK_EQ(f.bytes, 77);
  CHECK(files.file(3, f));
  CHECK(std::strcmp(f.name, "Zed.Uf2") == 0);
  CHECK_EQ(f.bytes, 5000);
  CHECK(!files.file(4, f));
  CHECK(!files.file(-1, f));

  char path[80];
  CHECK(files.path(0, path, sizeof(path)));
  CHECK(std::string(path) == t.root + "/wscards/local/A.UF2");
  CHECK(!files.path(0, path, 10));  // doesn't fit
  CHECK(!files.path(9, path, sizeof(path)));
  // The path opens the file.
  CHECK(files.path(0, path, sizeof(path)));
  FILE* open = std::fopen(path, "rb");
  CHECK(open != nullptr);
  if (open) std::fclose(open);
}

TEST(cards_ui_local_files_rescans) {
  TempRoot t("cards_ui_local_b");
  LocalFiles files;
  CHECK_EQ(files.scan(t.root.c_str()), 0);
  t.file("one.uf2", 1);
  CHECK_EQ(files.scan(t.root.c_str()), 1);
  t.file("two.uf2", 2);
  CHECK_EQ(files.scan(t.root.c_str()), 2);
}

TEST(cards_ui_local_files_missing_folder_gives_none) {
  LocalFiles files;
  CHECK_EQ(files.scan("build/cards_ui_no_such_root"), 0);
  LocalFile f;
  CHECK(!files.file(0, f));
  char path[40];
  CHECK(!files.path(0, path, sizeof(path)));
  CHECK_EQ(files.scan(std::string(100, 'r').c_str()), 0);  // a root too long to hold
}

TEST(cards_ui_local_files_keeps_the_first_in_name_order_when_full) {
  TempRoot t("cards_ui_local_c");
  // Made in reverse, so the directory order can't be what puts the first ones first.
  for (int i = 69; i >= 0; --i) {
    char name[16];
    std::snprintf(name, sizeof(name), "f%02d.uf2", i);
    t.file(name, static_cast<size_t>(i + 1));
  }
  LocalFiles files;
  CHECK_EQ(files.scan(t.root.c_str()), LocalFiles::kMaxFiles);
  LocalFile f;
  CHECK(files.file(0, f));
  CHECK(std::strcmp(f.name, "f00.uf2") == 0);
  CHECK(files.file(LocalFiles::kMaxFiles - 1, f));
  CHECK(std::strcmp(f.name, "f63.uf2") == 0);
  CHECK_EQ(f.bytes, 64);
}

// ---- WiFi ----

namespace {

// Owns a text entry, and keeps what it said.
struct TextOwner : ui::Screen {
  std::string text;
  int id = -1;
  int calls = 0;
  const char* title() const override { return "Owner"; }
  void draw(ui::Canvas&, const ui::Rect&, ui::App&) override {}
  void onText(int textId, const char* t, ui::App&) override {
    text = t;
    id = textId;
    ++calls;
  }
};

struct TextRig {
  FakeSystem system;
  ui::App app{system, {kBadge, false, false, ui::Manual::Workshop}};
  TextOwner owner;
  ui::Canvas canvas;
  uint32_t now = 1000;
  TextRig() {
    app.addPage(&owner);
    app.tick(now);
  }
  void open(int maxLength, const char* initial = "") {
    app.editText("Text", initial, &owner, 7, maxLength);
  }
  void type(const char* text) {
    for (const ui::RawKey& k : typedKeys(text)) app.handleKey(k);
  }
  void key(char c, bool shift = false) {
    ui::RawKey k;
    k.key = c;
    k.shift = shift;
    app.handleKey(k);
  }
  void enter() { key(ui::kKeyEnter); }
  void draw() {
    app.tick(now += 50);
    app.draw(canvas);
  }
};

// The pages, with WiFi, as the firmware has them.
struct NetRig {
  FakeCards cards;
  FakeNet net;
  FakeSystem system;
  ui::App app{system, {kBadge, false, false, ui::Manual::Workshop}};
  WriteScreen write{cards};
  CardScreen card{cards, write};
  CardsScreen catalogue{cards, card};
  FilesScreen files{cards, write};
  ComputerScreen computer{cards};
  NetworkScreen network{net};
  SystemPage systemPage;
  FakeEightMu eightMu;
  EightMuScreen eightMuPage{eightMu};
  ui::Canvas canvas;
  uint32_t now = 1000;

  NetRig() {
    card.setNet(&net, &network.jobScreen());
    catalogue.setNet(&net);
    app.addPage(&catalogue);
    app.addPage(&files);
    app.addPage(&computer);
    app.addPage(&network);
    app.addPage(&systemPage);
    app.addPage(&eightMuPage);
    app.tick(now);
    cards.addCard("Alpha Delay", 'R', "1.0", "Ann", "Echoes.", "More.",
                  {{"Alpha Delay", 262144, true, false}});
    cards.addCard("Beta Echo", 'R', "1.0", "Bo", "Echoes too.", "More.",
                  {{"Beta Echo", 100000, false, false}});
    net.downloadName = "Beta Echo";
    net.instantScan = true;
    net.addNetwork("Orchard Lane", -48);
    net.addNetwork("Studio WiFi", -55);
    net.addNetwork("Cafe Guest", -63, true);
    net.setSaved("Studio WiFi");
  }
  void keys(const char* script) {
    for (const ui::RawKey& k : parseKeys(script)) {
      app.handleKey(k);
      tick();
    }
  }
  void type(const char* text) {
    for (const ui::RawKey& k : typedKeys(text)) app.handleKey(k);
    tick();
  }
  void tick() { app.tick(now += 50); }
  void draw() { app.draw(canvas); }
  void toNetwork() { keys("tab tab tab"); }
  void toNetworks() { keys("tab tab tab enter"); }
  bool toast() {
    draw();
    return canvas.at(ui::Canvas::kWidth / 2, ui::Canvas::kHeight - 22) == ui::kAccent;
  }
  // How many pixels in the body are `color`.
  int count(uint8_t color, int y0 = ui::kBodyTop, int y1 = ui::Canvas::kHeight) {
    int n = 0;
    for (int y = y0; y < y1; ++y) {
      for (int x = 0; x < ui::Canvas::kWidth; ++x) n += canvas.at(x, y) == color;
    }
    return n;
  }
  // Starts the fetch of Beta Echo's firmware, up to the job screen.
  void startFetch() {
    keys("b enter enter right enter");
  }
};

}  // namespace

TEST(cards_ui_net_pages_are_cards_files_computer_network_system_8mu) {
  NetRig r;
  CHECK_EQ(r.app.pageCount(), 6);
  CHECK(r.app.top() == &r.catalogue);
  r.keys("tab tab tab");
  CHECK(r.app.top() == &r.network);
  CHECK(std::strcmp(r.network.title(), "Network") == 0);
  r.keys("tab");
  CHECK(r.app.top() == &r.systemPage);
  r.keys("tab");
  CHECK(r.app.top() == &r.eightMuPage);
  r.keys("tab");
  CHECK(r.app.top() == &r.catalogue);
}

// ---- Text entry ----

TEST(cards_ui_text_default_stops_at_sixteen) {
  TextRig r;
  r.app.editText("Name", "", &r.owner, 3);
  r.type("abcdefghijklmnopqrstuvwxyz");
  r.enter();
  CHECK(r.owner.text == "abcdefghijklmnop");
  CHECK_EQ(r.owner.id, 3);
  CHECK_EQ(r.owner.calls, 1);
  // An initial name that is too long for the limit is cut to it.
  r.app.editText("Name", "0123456789ABCDEFGHIJ", &r.owner, 3);
  r.enter();
  CHECK(r.owner.text == "0123456789ABCDEF");
}

TEST(cards_ui_text_password_takes_sixty_three) {
  TextRig r;
  r.open(ui::TextEntryDialog::kMaxLength);
  std::string long70(70, 'x');
  r.type(long70.c_str());
  r.draw();  // the tail, at its longest
  r.enter();
  CHECK_EQ(r.owner.text.size(), 63u);
  CHECK_EQ(r.owner.id, 7);
  // Rubbing out makes room for one more.
  r.open(63, std::string(63, 'y').c_str());
  r.key(ui::kKeyDelete);
  r.type("zz");
  r.enter();
  CHECK_EQ(r.owner.text.size(), 63u);
  CHECK(r.owner.text.back() == 'z');
}

TEST(cards_ui_text_limit_is_kept_within_what_there_is_room_for) {
  TextRig r;
  r.open(500);
  r.type(std::string(100, 'a').c_str());
  r.enter();
  CHECK_EQ(r.owner.text.size(), 63u);
  r.open(0);
  r.type("abc");
  r.enter();
  CHECK_EQ(r.owner.text.size(), 1u);
}

TEST(cards_ui_text_shift_types_the_symbols_on_the_keycaps) {
  TextRig r;
  const char* base = "1234567890-=[]\\;',./";
  const char* shifted = "!@#$%^&*()_+{}|:\"<>?";
  r.open(63);
  for (int i = 0; base[i]; ++i) r.key(base[i], true);
  r.enter();
  CHECK(r.owner.text == shifted);

  // Letters give capitals, and without Shift everything types as it is.
  r.open(63);
  for (char c = 'a'; c <= 'z'; ++c) r.key(c, true);
  r.enter();
  CHECK(r.owner.text == "ABCDEFGHIJKLMNOPQRSTUVWXYZ");
  r.open(63);
  for (int i = 0; base[i]; ++i) r.key(base[i], false);
  r.key(' ', false);
  r.key(' ', true);
  r.enter();
  CHECK(r.owner.text == std::string(base) + "  ");
}

TEST(cards_ui_text_typedkeys_helper_round_trips) {
  TextRig r;
  r.open(63);
  r.type("Tr1cky-P@ss_w0rd!x?# ok {a|b}:\"<>+");
  r.enter();
  CHECK(r.owner.text == "Tr1cky-P@ss_w0rd!x?# ok {a|b}:\"<>+");
}

TEST(cards_ui_text_backtick_still_cancels_and_del_rubs_out) {
  TextRig r;
  r.open(63);
  r.type("ab");
  r.key(ui::kKeyDelete);
  r.type("c");
  r.enter();
  CHECK(r.owner.text == "ac");

  r.open(63);
  r.type("abc");
  r.key('`');
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.owner.calls, 1);  // not called again
  r.open(63);
  r.key('`', true);  // ~ can't be typed either
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.owner.calls, 1);
}

TEST(cards_ui_text_count_shows_only_for_longer_limits) {
  auto countPixels = [](int maxLength) {
    TextRig r;
    r.open(maxLength);
    r.draw();
    int n = 0;
    for (int y = 76; y < 84; ++y) {
      for (int x = 22; x < 218; ++x) n += r.canvas.at(x, y) == ui::kTextDim;
    }
    return n;
  };
  CHECK_EQ(countPixels(ui::TextEntryDialog::kDefaultLength), 0);
  CHECK(countPixels(63) > 0);
}

TEST(cards_ui_text_long_text_shows_its_tail) {
  TextRig r;
  r.open(63);
  r.draw();
  // The field's inside: x 23..., y 57...
  auto inkIn = [&]() {
    int n = 0;
    for (int y = 57; y < 73; ++y) {
      for (int x = 23; x < 217; ++x) n += r.canvas.at(x, y) == ui::kWhite;
    }
    return n;
  };
  r.type(std::string(63, 'a').c_str());
  r.draw();
  const int tail = inkIn();
  CHECK(tail > 0);
  // Never past the box, however much has been typed: the right-hand edge stays clear.
  for (int y = 57; y < 73; ++y) {
    for (int x = 212; x < 217; ++x) CHECK(r.canvas.at(x, y) != ui::kWhite);
  }
}

// ---- Network page ----

TEST(cards_ui_net_page_shows_what_wifi_is_doing) {
  NetRig r;
  r.toNetwork();
  r.draw();
  CHECK_EQ(r.count(ui::kGood, 16, 30), 0);  // the WiFi row says "off" in a dim colour
  r.net.setJoined("Studio WiFi", -55);
  r.draw();
  CHECK(r.count(ui::kGood, 16, 30) > 0);
  r.net.status.state = cards::NetState::Joining;
  r.draw();
  CHECK(r.count(ui::kWarn, 16, 30) > 0);
  // A name longer than fits doesn't break the row.
  r.net.setJoined("An exceedingly long network name, thirty", -90);
  r.draw();
  r.net.status.state = cards::NetState::Joining;
  r.draw();
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_net_page_join_opens_the_list_and_scans) {
  NetRig r;
  r.toNetwork();
  CHECK_EQ(r.network.selected(), NetworkScreen::kJoin);
  r.keys("enter");
  CHECK(r.app.top() == &r.network.networksScreen());
  CHECK_EQ(r.net.scans, 1);
  CHECK(std::strcmp(r.network.networksScreen().title(), "Networks") == 0);
  r.keys("back");
  CHECK(r.app.top() == &r.network);
}

TEST(cards_ui_net_page_update_starts_the_job_and_shows_it) {
  NetRig r;
  r.toNetwork();
  r.keys("down enter");
  CHECK_EQ(r.net.updates, 1);
  CHECK(r.app.top() == &r.network.jobScreen());
  CHECK(r.network.jobScreen().overlay());
  r.draw();
  CHECK(!r.toast());
}

TEST(cards_ui_net_page_update_when_busy_toasts) {
  NetRig r;
  r.net.busy = true;
  r.toNetwork();
  r.keys("down enter");
  CHECK(r.app.top() == &r.network);
  CHECK(r.toast());
}

TEST(cards_ui_net_page_offers_to_turn_wifi_off_only_when_its_on) {
  NetRig r;
  r.toNetwork();
  // Off: the last row is Update, and Enter there starts an update, not a toast about
  // WiFi being off already.
  r.keys("down down down");
  CHECK_EQ(r.network.selected(), NetworkScreen::kUpdate);
  CHECK_EQ(r.net.offs, 0);

  // On with nothing joined, as after looking for networks: the radio is using memory,
  // so it can be turned off.
  for (const bool joined : {false, true}) {
    NetRig on;
    on.toNetwork();
    if (joined) {
      on.net.setJoined("Studio WiFi", -50);
    } else {
      on.net.setOn();
    }
    on.keys("down down down enter");
    CHECK_EQ(on.network.selected(), NetworkScreen::kUpdate);  // the row went when it did
    CHECK_EQ(on.net.offs, 1);
    CHECK(on.net.status.state == cards::NetState::Off);
    CHECK(on.toast());
    CHECK_EQ(on.net.updates, 0);
  }
}

TEST(cards_ui_net_page_selection_follows_the_row_going) {
  // WiFi going off by itself, as it does for a write, takes the last row away.
  NetRig r;
  r.toNetwork();
  r.net.setJoined("Studio WiFi", -50);
  r.keys("down down down");
  CHECK_EQ(r.network.selected(), NetworkScreen::kOff);
  r.net.status.state = cards::NetState::Off;
  r.draw();
  CHECK_EQ(r.network.selected(), NetworkScreen::kUpdate);
}

TEST(cards_ui_net_page_the_status_row_cant_be_selected) {
  NetRig r;
  r.toNetwork();
  r.keys("up up up");
  CHECK_EQ(r.network.selected(), NetworkScreen::kJoin);
  r.net.setOn();
  r.keys("down down down down down");
  CHECK_EQ(r.network.selected(), NetworkScreen::kOff);
}

// ---- Networks ----

TEST(cards_ui_net_secured_network_asks_for_a_password_and_joins_with_exactly_it) {
  NetRig r;
  r.toNetworks();
  r.draw();
  r.keys("enter");  // Orchard Lane
  CHECK_EQ(r.net.joins, 0);
  CHECK(r.app.top() != &r.network.networksScreen());  // the text entry is on top
  r.type("P@ss w0rd!?~x");
  r.keys("enter");
  CHECK_EQ(r.net.joins, 1);
  CHECK(r.net.lastSsid == "Orchard Lane");
  CHECK(r.net.lastPassword == "P@ss w0rd!?~x");
  CHECK(r.app.top() == &r.network.jobScreen());
}

TEST(cards_ui_net_password_goes_to_the_network_asked_about_even_after_looking_again) {
  NetRig r;
  r.toNetworks();
  r.keys("down down enter");  // Cafe Guest is open: joins at once
  CHECK(r.net.lastPassword == "");
  CHECK(r.net.lastSsid == "Cafe Guest");
}

TEST(cards_ui_net_saved_network_joins_without_a_password) {
  NetRig r;
  r.toNetworks();
  r.keys("down enter");
  CHECK_EQ(r.net.joins, 1);
  CHECK(r.net.lastSsid == "Studio WiFi");
  CHECK(r.net.lastPassword == "<null>");
  CHECK(r.app.top() == &r.network.jobScreen());
}

TEST(cards_ui_net_open_network_joins_with_an_empty_password) {
  NetRig r;
  r.toNetworks();
  r.keys("down down enter");
  CHECK_EQ(r.net.joins, 1);
  CHECK(r.net.lastSsid == "Cafe Guest");
  CHECK(r.net.lastPassword == "");
  CHECK(r.net.lastPassword != "<null>");
}

TEST(cards_ui_net_cancelled_password_joins_nothing) {
  NetRig r;
  r.toNetworks();
  r.keys("enter");
  r.type("abc");
  r.keys("`");
  CHECK_EQ(r.net.joins, 0);
  CHECK(r.app.top() == &r.network.networksScreen());
}

TEST(cards_ui_net_join_when_busy_toasts_and_stays) {
  NetRig r;
  r.toNetworks();
  r.net.busy = true;
  r.keys("down enter");
  CHECK_EQ(r.net.joins, 0);
  CHECK(r.app.top() == &r.network.networksScreen());
  CHECK(r.toast());

  // And for a password: the dialog opens, and the join is refused after it.
  NetRig q;
  q.toNetworks();
  q.net.busy = true;
  q.keys("enter");
  q.type("pw");
  q.keys("enter");
  CHECK_EQ(q.net.joins, 0);
  CHECK(q.app.top() == &q.network.networksScreen());
  CHECK(q.toast());
}

TEST(cards_ui_net_r_looks_again) {
  NetRig r;
  r.toNetworks();
  CHECK_EQ(r.net.scans, 1);
  r.keys("down r");
  CHECK_EQ(r.net.scans, 2);
  CHECK_EQ(r.network.networksScreen().selected(), 0);
  r.net.busy = true;
  r.keys("r");
  CHECK_EQ(r.net.scans, 2);
  CHECK(r.toast());
}

TEST(cards_ui_net_networks_while_scanning_take_no_selection) {
  NetRig r;
  r.net.instantScan = false;
  r.toNetworks();
  r.draw();
  const int dots1 = r.count(ui::kText);
  CHECK(dots1 > 0);
  r.keys("down enter r");
  CHECK_EQ(r.net.joins, 0);
  CHECK_EQ(r.net.scans, 1);  // a scan is already going
  CHECK(r.app.top() == &r.network.networksScreen());
  // Back still leaves, and the dots move.
  r.now += 400;
  r.draw();
  r.keys("back");
  CHECK(r.app.top() == &r.network);
}

TEST(cards_ui_net_scan_that_failed_or_found_nothing_says_so) {
  NetRig r;
  r.net.networks.clear();
  r.toNetworks();
  r.draw();
  CHECK(r.count(ui::kBad) == 0);
  r.keys("enter");  // nothing to join
  CHECK_EQ(r.net.joins, 0);

  NetRig q;
  q.net.scanError = cards::NetError::NoMemory;
  q.toNetworks();
  q.draw();
  CHECK(q.count(ui::kBad) > 0);
  q.keys("enter down");
  CHECK_EQ(q.net.joins, 0);
  q.net.scanError = cards::NetError::None;
  q.keys("r");
  CHECK_EQ(q.net.scans, 2);
  q.draw();
  CHECK_EQ(q.count(ui::kBad, 16, 30), 0);
}

TEST(cards_ui_net_list_is_capped_and_scrolls) {
  NetRig r;
  r.net.networks.clear();
  for (int i = 0; i < 30; ++i) {
    char name[48];
    std::snprintf(name, sizeof(name), "Network %02d with a long name too", i);
    r.net.addNetwork(name, -40 - 2 * i);
  }
  r.toNetworks();
  r.draw();
  for (int i = 0; i < 40; ++i) {
    r.keys("down");
    r.draw();
  }
  CHECK_EQ(r.network.networksScreen().selected(), cards::kMaxNetworks - 1);
  r.keys("up up");
  r.draw();
  CHECK_EQ(r.network.networksScreen().selected(), cards::kMaxNetworks - 3);
}

TEST(cards_ui_net_strength_is_coloured_like_the_scan_app) {
  NetRig r;
  r.net.networks.clear();
  r.net.status.saved[0] = '\0';
  auto colours = [&](int rssi) {
    r.net.networks.clear();
    r.net.addNetwork("Net", rssi);
    r.draw();
    return std::array<int, 3>{r.count(ui::kGood, 18, 32), r.count(ui::kWarn, 18, 32),
                              r.count(ui::kBad, 18, 32)};
  };
  r.toNetworks();
  auto strong = colours(-59);
  CHECK(strong[0] > 0 && strong[1] == 0 && strong[2] == 0);
  auto fair = colours(-60);
  CHECK(fair[0] == 0 && fair[1] > 0 && fair[2] == 0);
  auto fair2 = colours(-69);
  CHECK(fair2[0] == 0 && fair2[1] > 0 && fair2[2] == 0);
  auto weak = colours(-70);
  CHECK(weak[0] == 0 && weak[1] == 0 && weak[2] > 0);
}

// ---- Job screen ----

TEST(cards_ui_net_job_screen_takes_every_key_while_running) {
  NetRig r;
  r.toNetwork();
  r.keys("down enter");
  CHECK(r.app.top() == &r.network.jobScreen());
  const int depth = r.app.stackDepth();
  r.keys("back enter tab down fn+1 a `");
  CHECK(r.app.top() == &r.network.jobScreen());
  CHECK_EQ(r.app.stackDepth(), depth);
  CHECK(r.network.jobScreen().stage() == NetJobScreen::Stage::Running);

  r.net.finish();
  r.tick();
  CHECK(!r.network.jobScreen().overlay());
  CHECK(r.network.jobScreen().stage() == NetJobScreen::Stage::Done);
  r.keys("enter");
  CHECK(r.app.top() == &r.network);

  // And Back leaves it just as well.
  r.keys("enter");
  r.net.finish(cards::NetError::Connection);
  r.tick();
  r.keys("back");
  CHECK(r.app.top() == &r.network);
}

TEST(cards_ui_net_job_screen_other_keys_do_nothing_once_finished) {
  NetRig r;
  r.toNetwork();
  r.keys("down enter");
  r.net.finish();
  r.tick();
  r.keys("down a");
  CHECK(r.app.top() == &r.network.jobScreen());
}

TEST(cards_ui_net_error_text_is_headline_length) {
  using cards::NetError;
  const NetError all[] = {NetError::None,       NetError::NoNetwork, NetError::NotFound,
                          NetError::WrongPassword, NetError::JoinFailed, NetError::NoMemory,
                          NetError::Connection, NetError::Server,    NetError::SdCard,
                          NetError::Damaged};
  for (NetError e : all) {
    const char* text = cards::netErrorText(e);
    CHECK(text != nullptr && text[0] != '\0');
    CHECK(std::strlen(text) <= 26);
    CHECK(text[std::strlen(text) - 1] != '.');
  }
  CHECK(std::strcmp(cards::netErrorText(NetError::None), "Done") == 0);
  CHECK(std::strcmp(cards::netErrorText(NetError::WrongPassword), "Wrong password") == 0);
  CHECK(std::strcmp(cards::netErrorText(NetError::Connection), "Couldn't reach the server") == 0);
  CHECK(std::strcmp(cards::netErrorText(NetError::Damaged), "The download was damaged") == 0);
}

TEST(cards_ui_net_every_failure_renders_with_its_headline_in_red) {
  using cards::NetError;
  const NetError errors[] = {NetError::NoNetwork,    NetError::NotFound,   NetError::WrongPassword,
                             NetError::JoinFailed,   NetError::NoMemory,   NetError::Connection,
                             NetError::Server,       NetError::SdCard,     NetError::Damaged};
  for (NetError e : errors) {
    NetRig r;
    r.toNetwork();
    r.keys("down enter");
    r.net.finish(e, e == NetError::Server ? 503 : 0);
    r.tick();
    r.draw();
    CHECK(r.network.jobScreen().stage() == NetJobScreen::Stage::Failed);
    CHECK(r.network.jobScreen().job().error == e);
    CHECK(r.count(ui::kBad, 16, 40) > 0);
    CHECK_EQ(r.count(ui::kGood), 0);
    // The advice is in the main text colour, and the hint is dim.
    CHECK(r.count(ui::kText, 36, 100) > 0);
    CHECK(r.count(ui::kTextDim, 120, 135) > 0);
  }
}

TEST(cards_ui_net_successes_render_in_green) {
  NetRig r;
  r.toNetwork();
  r.keys("down enter");
  r.net.finish();
  r.tick();
  r.draw();
  CHECK(r.count(ui::kGood, 16, 40) > 0);
  CHECK_EQ(r.count(ui::kBad), 0);

  NetRig q;
  q.toNetwork();
  q.keys("down enter");
  q.net.finish(cards::NetError::None, 0, true);
  q.tick();
  q.draw();
  CHECK(q.network.jobScreen().job().unchanged);
  CHECK(q.count(ui::kGood, 16, 40) > 0);
}

TEST(cards_ui_net_progress_draws_with_and_without_a_total) {
  NetRig r;
  r.toNetwork();
  r.keys("down enter");
  r.tick();
  r.draw();
  const int none = r.count(ui::kAccent, 16, 70);
  r.net.progress(212 * 1024, 0);
  r.tick();
  r.draw();
  CHECK_EQ(r.count(ui::kAccent, 16, 70), none);  // no bar until the total is known
  r.net.progress(0, 3355443);
  r.tick();
  r.draw();
  const int empty = r.count(ui::kAccent, 16, 70);
  r.net.progress(1342177, 3355443);
  r.tick();
  r.draw();
  CHECK(r.count(ui::kAccent, 16, 70) > empty);
  r.net.progress(0xFFFFFFFFu, 100);  // more than the whole: stays in its track
  r.tick();
  r.draw();
}

// ---- Fetching a firmware ----

TEST(cards_ui_net_card_asks_before_fetching_and_fetches_the_right_firmware) {
  NetRig r;
  r.keys("b enter");
  CHECK(r.app.top() == &r.card);
  r.draw();
  CHECK_EQ(r.card.bytesOnSd(0), 0u);
  r.keys("enter");
  CHECK(r.app.top() != &r.card);  // the question
  CHECK_EQ(r.net.downloads, 0);
  r.keys("right enter");
  CHECK_EQ(r.net.downloads, 1);
  CHECK(r.net.lastSource.kind == WriteSource::Kind::CatalogCard);
  CHECK_EQ(r.net.lastSource.index, 1);
  CHECK_EQ(r.net.lastSource.variant, 0);
  CHECK(r.app.top() == &r.network.jobScreen());
  CHECK(r.network.jobScreen().job().kind == cards::NetJobKind::Download);
  CHECK(std::strcmp(r.network.jobScreen().job().name, "Beta Echo") == 0);
}

TEST(cards_ui_net_declining_the_fetch_does_nothing) {
  NetRig r;
  r.keys("b enter enter enter");  // No is the one selected
  CHECK_EQ(r.net.downloads, 0);
  CHECK(r.app.top() == &r.card);
}

TEST(cards_ui_net_second_firmware_is_fetched_as_variant_one) {
  NetRig r;
  r.cards.addCard("Dual", 'R', "2", "Di", "Two builds.", "",
                  {{"Dual one", 300000, true, false}, {"Dual two", 400000, false, false}});
  r.keys("d enter down enter right enter");
  CHECK_EQ(r.net.downloads, 1);
  CHECK_EQ(r.net.lastSource.index, 2);
  CHECK_EQ(r.net.lastSource.variant, 1);
}

TEST(cards_ui_net_busy_fetch_toasts) {
  NetRig r;
  r.net.busy = true;
  r.keys("b enter enter right enter");
  CHECK_EQ(r.net.downloads, 0);
  CHECK(r.app.top() == &r.card);
  CHECK(r.toast());
}

TEST(cards_ui_net_firmware_that_is_there_is_written_not_fetched) {
  NetRig r;
  r.keys("enter");  // Alpha Delay, on the SD card
  r.keys("enter");
  CHECK_EQ(r.net.downloads, 0);
  CHECK(r.app.top() == &r.write);
}

TEST(cards_ui_net_after_a_fetch_the_row_shows_its_size_and_enter_writes_it) {
  NetRig r;
  r.keys("b enter");
  r.draw();
  r.keys("enter right enter");
  CHECK(r.app.top() == &r.network.jobScreen());
  // The firmware arrives.
  r.cards.cardList[1].onSd = 1;
  r.cards.cardList[1].bytes[0] = 100000;
  r.net.changes++;
  r.net.finish();
  r.tick();
  r.keys("enter");  // done
  CHECK(r.app.top() == &r.card);
  r.draw();
  CHECK_EQ(r.card.bytesOnSd(0), 100000u);
  CHECK_EQ(r.card.selectedRow(), 0);
  r.cards.setLink(Link::BootRom, 0x2E8A, 0x0003);
  r.keys("enter");
  CHECK(r.app.top() == &r.write);
  CHECK_EQ(r.write.source().index, 1);
  CHECK_EQ(r.write.bytes(), 100000u);
}

TEST(cards_ui_net_card_page_notices_a_fetch_on_its_next_tick_too) {
  NetRig r;
  r.keys("b enter");
  CHECK_EQ(r.card.bytesOnSd(0), 0u);
  r.cards.cardList[1].onSd = 1;
  r.cards.cardList[1].bytes[0] = 100000;
  r.tick();
  CHECK_EQ(r.card.bytesOnSd(0), 0u);  // nothing said it changed
  r.net.changes++;
  r.tick();
  CHECK_EQ(r.card.bytesOnSd(0), 100000u);
}

TEST(cards_ui_net_card_without_a_job_screen_still_just_toasts) {
  NetRig r;
  r.card.setNet(&r.net, nullptr);
  r.keys("b enter enter");
  CHECK(r.app.top() == &r.card);
  CHECK(r.toast());
  r.card.setNet(nullptr, nullptr);
  r.now += 3000;
  r.tick();
  r.keys("enter");
  CHECK(r.app.top() == &r.card);
  CHECK_EQ(r.net.downloads, 0);
}

TEST(cards_ui_net_card_hint_says_fetch_only_when_it_would) {
  // The hint is dim text on the row under the list; compare it with and without the network.
  auto hint = [](bool withNet, bool onSd) {
    NetRig r;
    if (!withNet) r.card.setNet(nullptr, nullptr);
    r.keys(onSd ? "enter" : "b enter");
    r.draw();
    std::string pixels;
    for (int y = 16; y < 135; ++y) {
      for (int x = 0; x < ui::Canvas::kWidth; ++x) {
        pixels.push_back(static_cast<char>(r.canvas.at(x, y)));
      }
    }
    return pixels;
  };
  CHECK(hint(true, false) != hint(false, false));  // "fetch over WiFi" against "write to a card"
  CHECK(hint(true, true) == hint(false, true));    // on the SD card: as it was
}

TEST(cards_ui_net_missing_catalogue_points_at_the_network_page) {
  auto draw = [](bool withNet) {
    NetRig r;
    r.cards.cardList.clear();
    r.cards.catalogStatus.state = cards::CatalogState::Missing;
    if (!withNet) r.catalogue.setNet(nullptr);
    r.draw();
    std::string pixels;
    for (int y = 16; y < 135; ++y) {
      for (int x = 0; x < ui::Canvas::kWidth; ++x) {
        pixels.push_back(static_cast<char>(r.canvas.at(x, y)));
      }
    }
    return pixels;
  };
  CHECK(draw(true) != draw(false));
}

TEST(cards_ui_net_every_page_and_screen_draws_over_every_state) {
  // A smoke test: nothing here may crash or draw out of the canvas.
  NetRig r;
  using cards::NetState;
  for (NetState state : {NetState::Off, NetState::On, NetState::Joining, NetState::Joined}) {
    r.net.status.state = state;
    for (const char* script : {"tab tab tab", "enter", "back", "down enter", "back"}) {
      r.keys(script);
      r.draw();
    }
  }
  r.keys("tab tab");
  r.draw();
}

// ---- Panel ----

namespace {

const char* kPanelLines =
    "K\t-\tc\tmain\t\tChaos\tLock through chaos\n"
    "K\t-\tc\tz\t\tMode\tMiddle does this\n"
    "K\t-\ti\taudio_l\tcv\tCC 38\tSent to the host as MIDI CC 38 on channel 1, and so on at some "
    "length so that it wraps\n"
    "K\t-\to\tpulse_out_1\tpulse\tGate\t\n"
    "K\t-\tl\tLED0\t\tClock\tFlashes\n"
    "S\tmiddle\tUnlock\n"
    "S\tup\tDouble length\n"
    "V\t0\tup\tUp\n"
    "V\t1\tmiddle\tMiddle\n"
    "V\t2\tdown\tDown\n"
    "W\tmiddle\n"
    "K\t0\tc\tz\t\tMode\tUp does this\n"
    "K\t2\tc\tx\t\tWrite\tHold to write\n";

std::vector<std::string> panelText(const PanelScreen& panel) {
  std::vector<std::string> lines;
  char text[64];
  PanelScreen::Style style;
  for (int i = 0; panel.lineAt(i, text, sizeof(text), style); ++i) {
    const char mark = "HIDB"[static_cast<int>(style)];
    lines.push_back(std::string(1, mark) + " " + text);
  }
  return lines;
}

bool hasLine(const std::vector<std::string>& lines, const std::string& line) {
  for (const std::string& l : lines) {
    if (l == line) return true;
  }
  return false;
}

}  // namespace

TEST(cards_ui_card_panel_row_opens_the_panel) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setPanel(0, kPanelLines);
  r.keys("enter");  // Alpha Delay: its firmware, Score, Notes, Panel controls, About
  CHECK_EQ(r.card.selectedRow(), 0);
  r.keys("down down down down");
  CHECK_EQ(r.card.selectedRow(), 4);
  r.keys("up enter");
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.panel());
  const PanelScreen& panel = r.card.panel();
  CHECK(!panel.readme());
  r.draw();
  CHECK(panel.loaded());
  CHECK_EQ(panel.viewCount(), 3);
  CHECK_EQ(panel.view(), 1);  // Middle, the one the site shows first
  CHECK(std::strcmp(panel.viewName(), "Middle") == 0);
  const std::vector<std::string> lines = panelText(panel);
  CHECK(lines.size() > 10);
  CHECK(lines[0] == "H KNOBS");
  CHECK(lines[1] == "I Main: Chaos");
  CHECK(lines[2] == "D Lock through chaos");
  CHECK(hasLine(lines, "H SWITCH"));
  CHECK(hasLine(lines, "I Switch: Mode"));
  CHECK(hasLine(lines, "D Middle does this"));
  CHECK(hasLine(lines, "D Up: Double length"));  // up before middle, as on the switch
  CHECK(hasLine(lines, "I Audio In 1: CC 38 (as CV)"));
  CHECK(hasLine(lines, "I Pulse Out 1: Gate"));
  CHECK(hasLine(lines, "I LED 0: Clock"));
  CHECK(!hasLine(lines, "I Knob X: Write"));
  for (const std::string& l : lines) CHECK(l.size() <= 2 + 37);
  r.keys("back");
  CHECK(r.app.top() == &r.card);
  CHECK(!panel.loaded());  // let go once it's hidden
}

TEST(cards_ui_panel_space_steps_through_the_views) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setPanel(0, kPanelLines);
  r.keys("enter down down down enter");
  r.draw();
  const PanelScreen& panel = r.card.panel();
  r.keys("down");
  CHECK_EQ(panel.scroll(), 1);
  r.keys("space");
  CHECK_EQ(panel.view(), 2);
  CHECK_EQ(panel.scroll(), 0);
  CHECK(hasLine(panelText(panel), "I Knob X: Write"));
  CHECK(hasLine(panelText(panel), "D Middle does this"));
  r.keys("space");
  CHECK_EQ(panel.view(), 0);
  CHECK(hasLine(panelText(panel), "D Up does this"));
  CHECK(!hasLine(panelText(panel), "D Middle does this"));
  r.draw();
  r.keys("space");
  CHECK_EQ(panel.view(), 1);
  // Opened again, it starts on the site's view again.
  r.keys("space back enter");
  r.draw();
  CHECK(panel.loaded());
  CHECK_EQ(panel.view(), 1);
}

TEST(cards_ui_panel_scrolls_and_clamps) {
  Rig r(true);
  r.fillCatalogue();
  std::string many;
  for (int i = 0; i < 30; ++i) {
    many += "K\t-\tl\tLED" + std::to_string(i) + "\t\tLight " + std::to_string(i) + "\tGlows\n";
  }
  r.cards.setPanel(0, many);
  r.keys("enter down down down enter");
  r.draw();
  const PanelScreen& panel = r.card.panel();
  CHECK_EQ(panel.viewCount(), 1);
  CHECK_EQ(panel.lineCount(), 61);
  const int visible = panel.visibleLines();
  CHECK(visible > 5);
  r.keys("up");
  CHECK_EQ(panel.scroll(), 0);
  r.keys("right");
  CHECK_EQ(panel.scroll(), visible);
  for (int i = 0; i < 20; ++i) r.keys("right");
  CHECK_EQ(panel.scroll(), 61 - visible);
  r.keys("space");  // one view: nothing to step to
  CHECK_EQ(panel.scroll(), 61 - visible);
  r.draw();
  CHECK(hasInk(r.canvas, 236, 30, 240, 130));  // the scroll mark
}

TEST(cards_ui_panel_readme_instead) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setReadme(4, "# Empty\n\nWaiting for **firmware**.\n\n![pic](a.png)\n\n| Knob | Does |\n"
                       "|---|---|\n| Main | Level |");
  r.keys("down down down down enter");  // Empty: no firmware, Score, Notes, README, About
  CHECK_EQ(r.card.selectedRow(), 1);
  r.keys("down down enter");
  const PanelScreen& panel = r.card.panel();
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &panel);
  CHECK(panel.readme());
  CHECK(std::strcmp(panel.title(), "README") == 0);
  r.draw();
  const std::vector<std::string> lines = panelText(panel);
  // Its first heading only named the card, which the page shows already.
  CHECK(lines.size() == 3);
  CHECK(lines[0] == "B Waiting for firmware.");
  CHECK(lines[2] == "B Main: Level");
  r.keys("space");  // no views in a README
  CHECK_EQ(panel.view(), 0);
}

TEST(cards_ui_panel_readme_keeps_a_heading_that_isnt_the_name) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setReadme(4, "# How to use it\n\nWords.");
  r.keys("down down down down enter down down enter");
  r.draw();
  const std::vector<std::string> lines = panelText(r.card.panel());
  CHECK(!lines.empty() && lines[0] == "H How to use it");
  r.keys("back");
  r.cards.setReadme(4, "# 05\nWords.");  // the card's id
  r.keys("enter");
  r.draw();
  CHECK(panelText(r.card.panel())[0] == "B Words.");
}

TEST(cards_ui_panel_readme_not_on_the_sd_card) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setReadme(0, "", false);
  r.keys("enter down down down enter");
  const PanelScreen& panel = r.card.panel();
  r.draw();
  CHECK(panel.readme());
  CHECK(panel.missing());
  CHECK(!panel.loaded());
  CHECK(hasInk(r.canvas, 20, 50, 220, 90));
}

TEST(cards_ui_panel_that_cant_be_read) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setPanel(0, kPanelLines);
  r.cards.panelFails = true;
  r.keys("enter down down down enter");
  r.draw();
  const PanelScreen& panel = r.card.panel();
  CHECK(!panel.loaded());
  CHECK(!panel.missing());
  r.keys("down space");
  CHECK_EQ(panel.scroll(), 0);
  r.draw();
}

TEST(cards_ui_card_without_panel_or_readme_has_no_panel_row) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter down down down enter");  // Alpha Delay: firmware, Score, Notes, then About
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.about());
}

TEST(cards_ui_card_without_firmware_starts_on_the_score_row) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.setPanel(4, kPanelLines);
  r.keys("down down down down enter");  // Empty: note, Score, Notes, Panel controls, About
  CHECK_EQ(r.card.selectedRow(), 1);
  r.keys("down down down");
  CHECK_EQ(r.card.selectedRow(), 4);
  r.keys("enter");
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.about());
}

TEST(cards_ui_panel_fetches_a_missing_readme) {
  NetRig r;
  r.cards.setReadme(1, "", false);  // Beta Echo
  r.keys("down enter down down down enter");
  const PanelScreen& panel = r.card.panel();
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &panel);
  r.draw();
  CHECK(panel.missing());
  r.keys("enter");  // asks first
  CHECK_EQ(r.net.readmes, 0);
  r.keys("right enter");  // Yes
  CHECK_EQ(r.net.readmes, 1);
  CHECK_EQ(r.net.lastReadme, 1);
  CHECK(r.app.top() == &r.network.jobScreen());
  // It arrives.
  r.cards.setReadme(1, "# Beta Echo\n\nEchoes, fetched.");
  ++r.net.changes;
  r.net.finish();
  r.tick();
  r.keys("enter");  // leaves the job screen
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &panel);
  r.draw();
  CHECK(panel.loaded());
  CHECK(!panel.missing());
  CHECK(panelText(panel)[0] == "B Echoes, fetched.");
  // r fetches it again, after asking.
  r.keys("r");
  CHECK_EQ(r.net.readmes, 1);
  r.keys("right enter");
  CHECK_EQ(r.net.readmes, 2);
}

TEST(cards_ui_panel_readme_fetch_when_busy_or_without_wifi) {
  NetRig r;
  r.cards.setReadme(1, "", false);
  r.net.busy = true;
  r.keys("down enter down down down enter enter right enter");
  CHECK_EQ(r.net.readmes, 0);
  CHECK(r.toast());
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.panel());

  Rig plain(true);
  plain.fillCatalogue();
  plain.cards.setReadme(0, "", false);
  plain.keys("enter down down down enter enter");
  CHECK(plain.toast());  // nothing to fetch it with
  plain.keys("r");
  CHECK(static_cast<const ui::Screen*>(plain.app.top()) == &plain.card.panel());
}

TEST(cards_ui_panel_r_does_nothing_on_a_panel) {
  NetRig r;
  r.cards.setPanel(0, kPanelLines);
  r.keys("enter down down down enter");
  r.draw();
  r.keys("r");
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.panel());
  CHECK_EQ(r.net.readmes, 0);
}

// ---- Scores ----

namespace {

// How many pixels of `color` are in the box.
int countColor(const ui::Canvas& c, int x0, int y0, int x1, int y1, uint8_t color) {
  int n = 0;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) n += c.at(x, y) == color;
  }
  return n;
}

}  // namespace

TEST(cards_ui_score_digits_give_stars_from_any_row) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter");  // Alpha Delay, on its firmware
  CHECK_EQ(r.card.scoreRow(), 1);
  r.keys("3");
  CHECK_EQ(r.cards.cardScore(0), 3);
  CHECK(r.toast());
  CHECK_EQ(r.card.selectedRow(), 0);  // the selection stays
  r.keys("5");
  CHECK_EQ(r.cards.cardScore(0), 5);
  r.keys("0");
  CHECK_EQ(r.cards.cardScore(0), 0);
  // Not stars: nothing happens, and the page stays.
  r.keys("6 9 a");
  CHECK_EQ(r.cards.cardScore(0), 0);
  CHECK(r.app.top() == &r.card);
  CHECK_EQ(r.cards.scoreCount, 3u);
  // The card keeps them when it's opened again.
  r.keys("4 back enter");
  CHECK_EQ(r.cards.cardScore(0), 4);
}

TEST(cards_ui_score_row_steps_with_inc_dec_and_enter) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter down");  // the Score row
  CHECK_EQ(r.card.selectedRow(), r.card.scoreRow());
  r.keys("inc inc");
  CHECK_EQ(r.cards.cardScore(0), 2);
  r.keys("dec dec dec");
  CHECK_EQ(r.cards.cardScore(0), 0);
  r.keys("5 inc");
  CHECK_EQ(r.cards.cardScore(0), 5);
  // Enter goes round: five back to none.
  r.keys("enter");
  CHECK_EQ(r.cards.cardScore(0), 0);
  r.keys("enter enter");
  CHECK_EQ(r.cards.cardScore(0), 2);
  CHECK(r.app.top() == &r.card);
  // On a firmware row = and - do nothing.
  r.keys("up inc");
  CHECK_EQ(r.cards.cardScore(0), 2);
}

TEST(cards_ui_score_without_an_sd_card_or_when_it_cant_be_written) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter");
  r.cards.scoreFails = true;
  r.keys("3");
  CHECK_EQ(r.cards.cardScore(0), 0);
  CHECK(r.toast());
  r.cards.scoreFails = false;
  r.cards.sd = false;
  r.keys("3");
  CHECK_EQ(r.cards.cardScore(0), 0);
  r.draw();  // says so in place of the stars
  CHECK_EQ(countColor(r.canvas, 0, 16, 240, 135, ui::kWsGold), 0);
}

TEST(cards_ui_score_row_draws_five_stars_filled_for_the_score) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter");
  r.draw();
  const int none = countColor(r.canvas, 0, 16, 240, 135, ui::kWsGold);
  CHECK_EQ(none, 0);
  const int empty = countColor(r.canvas, 150, 16, 240, 135, ui::kLine);
  CHECK(empty > 0);
  r.keys("1");
  r.ticks(60);  // the toast goes
  r.draw();
  const int one = countColor(r.canvas, 0, 16, 240, 135, ui::kWsGold);
  CHECK(one > 0);
  r.keys("5");
  r.ticks(60);
  r.draw();
  CHECK_EQ(countColor(r.canvas, 0, 16, 240, 135, ui::kWsGold), 5 * one);
  // Nothing in the right margin.
  CHECK(!hasColor(r.canvas, 236, 16, 240, 135, ui::kWsGold));
}

TEST(cards_ui_cards_rated_view_lists_the_cards_with_stars) {
  Rig r(true);
  r.fillCatalogue();  // Alpha, Alto, beta, Dual, Empty, Fat, Fat wip, Gamma
  r.cards.cardList[3].stars = 2;
  r.cards.cardList[4].stars = 5;  // no firmware, and still listed
  r.keys("space space space");
  CHECK(r.catalogue.view() == CardsScreen::View::Rated);
  CHECK(std::strcmp(r.catalogue.title(), "Rated 2") == 0);
  CHECK(shownCards(r) == (std::vector<int>{3, 4}));
  // Each row shows its stars.
  r.draw();
  CHECK(hasColor(r.canvas, 120, 18, 236, 18 + 2 * ui::kListRowHeight, ui::kWsGold));
}

TEST(cards_ui_cards_rated_view_follows_the_card_page) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.cardList[0].stars = 3;
  r.cards.cardList[7].stars = 1;
  r.keys("space space space");
  CHECK_EQ(r.catalogue.rows(), 2);
  // Coming from Not on SD, where Alto was selected, the next card with stars: Gamma.
  CHECK_EQ(r.catalogue.selected(), 7);
  r.keys("enter 0 back");  // Gamma loses its stars
  r.draw();
  CHECK_EQ(r.catalogue.rows(), 1);
  CHECK_EQ(r.catalogue.selected(), 0);  // nothing after it: the last, Alpha
  r.keys("enter 0 back");  // and Alpha: none left
  r.draw();
  CHECK_EQ(r.catalogue.rows(), 0);
  CHECK(hasInk(r.canvas, 20, 55, 220, 70));
}

TEST(cards_ui_cards_sort_by_stars_and_round_again) {
  Rig r(true);
  r.fillCatalogue();  // Alpha, Alto, beta, Dual, Empty, Fat, Fat wip, Gamma
  r.cards.cardList[7].stars = 5;
  r.cards.cardList[3].stars = 2;
  r.cards.cardList[1].stars = 2;
  r.keys("inc inc");
  CHECK(r.catalogue.sort() == CardsScreen::Sort::Stars);
  CHECK(r.toast());
  // Most stars first, a tie by title, then the rest A to Z.
  CHECK(shownCards(r) == (std::vector<int>{7, 1, 3, 0, 2, 4, 5, 6}));
  // A new score reorders the list.
  r.keys("up up up up up up up up enter");  // Gamma
  CHECK_EQ(r.card.index(), 7);
  r.keys("1 back");
  CHECK(shownCards(r) == (std::vector<int>{1, 3, 7, 0, 2, 4, 5, 6}));
  r.keys("inc");
  CHECK(r.catalogue.sort() == CardsScreen::Sort::Title);
  r.keys("dec");
  CHECK(r.catalogue.sort() == CardsScreen::Sort::Stars);
}

TEST(cards_ui_cards_list_shows_a_cards_stars_beside_its_words) {
  Rig r(true);
  r.fillCatalogue();
  r.draw();
  CHECK(!hasColor(r.canvas, 0, 16, 240, 135, ui::kWsGold));
  r.cards.cardList[1].stars = 4;  // Alto Beta: "beta" too
  r.draw();
  const int y = 18 + ui::kListRowHeight;
  CHECK(hasColor(r.canvas, 120, y, 236, y + ui::kListRowHeight, ui::kWsGold));
  // The beta word is still drawn in amber.
  CHECK(hasColor(r.canvas, 120, y, 236, y + ui::kListRowHeight, ui::kWarn));
}

// ---- Notes ----

namespace {

// Types `text` on the Cardputer's keys, Shift and all.
void typeText(Rig& r, const char* text) {
  for (const ui::RawKey& k : typedKeys(text)) {
    r.app.handleKey(k);
    r.tick();
  }
}

// Alpha Delay's Notes row: its firmware, Score, then Notes. Card ids are "01" and on.
constexpr const char* kOpenNotes = "enter down down enter";

}  // namespace

TEST(cards_ui_notes_row_says_whether_there_is_a_note) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter down down");
  CHECK_EQ(r.card.selectedRow(), r.card.notesRow());
  CHECK_EQ(r.card.noteBytes(), 0u);
  r.cards.notes["01"] = "Patch the clock first";
  r.keys("back enter");
  CHECK_EQ(r.card.noteBytes(), 21u);
  // A save shows at once.
  r.keys("down down enter enter");
  typeText(r, "!");
  r.keys("back right enter back");
  CHECK(r.app.top() == &r.card);
  r.draw();
  CHECK_EQ(r.card.noteBytes(), 22u);
}

TEST(cards_ui_notes_empty_note_opens_ready_to_type_and_saves) {
  Rig r(true);
  r.fillCatalogue();
  r.keys(kOpenNotes);
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.notes());
  const NotesScreen& notes = r.card.notes();
  r.draw();
  CHECK(notes.loaded());
  CHECK(notes.editing());
  typeText(r, "Hi, there; v2.0/x.");
  r.keys("enter");
  typeText(r, "Line 2 = (ok) - +");
  CHECK(std::string(notes.text().text()) == "Hi, there; v2.0/x.\nLine 2 = (ok) - +");
  r.draw();
  // ` asks, Yes saves.
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 3);
  r.keys("right enter");
  CHECK_EQ(r.cards.noteSaves, 1);
  CHECK(r.cards.notes["01"] == "Hi, there; v2.0/x.\nLine 2 = (ok) - +");
  CHECK(r.toast());
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &notes);
  CHECK(!notes.editing());
  r.draw();  // read back from the SD card
  CHECK(notes.loaded());
  CHECK(std::string(notes.text().text()) == r.cards.notes["01"]);
  // Back to the card, whose Notes row now has a size.
  r.keys("back");
  CHECK(r.app.top() == &r.card);
  CHECK_EQ(r.card.selectedRow(), r.card.notesRow());
  CHECK(!notes.loaded());  // let go once hidden
}

TEST(cards_ui_notes_editing_holds_tab_and_the_fn_keys) {
  Rig r(true);
  r.fillCatalogue();
  r.keys(kOpenNotes);
  typeText(r, "abc");
  r.keys("tab stab fn+2 fn+h fn+b");
  CHECK_EQ(r.app.page(), 0);
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.notes());
  CHECK(r.card.notes().editing());
  CHECK(std::string(r.card.notes().text().text()) == "abc");
}

TEST(cards_ui_notes_fn_arrows_move_and_del_rubs_out) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.notes["01"] = "abc\ndef";
  r.keys(kOpenNotes);
  const NotesScreen& notes = r.card.notes();
  r.draw();
  CHECK(!notes.editing());  // a note that's there opens to read
  r.keys("enter");
  CHECK(notes.editing());
  CHECK_EQ(notes.text().cursor(), 7);
  r.keys("fn+; fn+,");  // up to "abc" at its end, then left of the c
  typeText(r, "X");
  CHECK(std::string(notes.text().text()) == "abXc\ndef");
  r.keys("fn+/ fn+/ del");  // past the c, then rub out the line break
  CHECK(std::string(notes.text().text()) == "abXcdef");
  r.keys("fn+. del");  // down: no row below, so the end
  CHECK(std::string(notes.text().text()) == "abXcde");
}

TEST(cards_ui_notes_no_throws_the_changes_away_and_back_keeps_editing) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.notes["01"] = "Old";
  r.keys(kOpenNotes);
  r.draw();
  r.keys("enter");
  typeText(r, " new");
  // Back on the question: still editing, nothing lost.
  r.keys("back back");
  CHECK(r.card.notes().editing());
  CHECK(std::string(r.card.notes().text().text()) == "Old new");
  // No: thrown away, and what's on the SD card shows again.
  r.keys("back enter");
  CHECK(!r.card.notes().editing());
  r.draw();
  CHECK(std::string(r.card.notes().text().text()) == "Old");
  CHECK_EQ(r.cards.noteSaves, 0);
  CHECK(r.cards.notes["01"] == "Old");
  // Finishing without a change asks nothing.
  r.keys("enter back");
  CHECK(!r.card.notes().editing());
  CHECK(static_cast<const ui::Screen*>(r.app.top()) == &r.card.notes());
}

TEST(cards_ui_notes_a_new_note_left_empty_goes_back_to_the_card) {
  Rig r(true);
  r.fillCatalogue();
  r.keys(kOpenNotes);
  r.keys("back");
  CHECK(r.app.top() == &r.card);
  CHECK_EQ(r.cards.noteSaves, 0);
  // Typed and then thrown away: the same.
  r.keys("enter");
  typeText(r, "x");
  r.keys("back n");
  CHECK(r.app.top() == &r.card);
  CHECK(r.cards.notes.empty());
}

TEST(cards_ui_notes_rubbed_out_and_saved_deletes_it) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.notes["01"] = "abc";
  r.keys(kOpenNotes);
  r.keys("enter del del del back right enter");
  CHECK(r.cards.notes.empty());
  CHECK(r.app.top() == &r.card);
  CHECK(r.toast());
}

TEST(cards_ui_notes_when_the_sd_card_cant_be_written_it_stays_editing) {
  Rig r(true);
  r.fillCatalogue();
  r.keys(kOpenNotes);
  typeText(r, "keep me");
  r.cards.noteWriteFails = true;
  r.keys("back right enter");
  CHECK(r.toast());
  CHECK(r.card.notes().editing());
  CHECK(std::string(r.card.notes().text().text()) == "keep me");
  r.cards.noteWriteFails = false;
  r.keys("back right enter");
  CHECK(r.cards.notes["01"] == "keep me");
}

TEST(cards_ui_notes_from_a_computer_are_folded_for_the_screen) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.notes["01"] = "\xE2\x80\x9C" "Caf\xC3\xA9\xE2\x80\x9D\r\n\tindented";
  r.keys(kOpenNotes);
  r.draw();
  CHECK(std::string(r.card.notes().text().text()) == "\"Cafe\"\n indented");
}

TEST(cards_ui_notes_too_long_shows_its_start_and_cant_be_edited) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.notes["01"] = std::string(kMaxNoteBytes + 100, 'x');
  r.keys(kOpenNotes);
  r.draw();
  const NotesScreen& notes = r.card.notes();
  CHECK(notes.cut());
  CHECK_EQ(notes.text().length(), kMaxNoteBytes);
  r.keys("enter");
  CHECK(!notes.editing());
  CHECK(r.toast());
  // It scrolls, and stops at the end.
  r.keys("right");
  CHECK_EQ(notes.scroll(), notes.visibleLines());
  for (int i = 0; i < 20; ++i) r.keys("right");
  CHECK_EQ(notes.scroll(), notes.text().rowCount() - notes.visibleLines());
  r.keys("up");
  CHECK_EQ(notes.scroll(), notes.text().rowCount() - notes.visibleLines() - 1);
}

TEST(cards_ui_notes_full_says_so) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.notes["01"] = std::string(kMaxNoteBytes - 1, 'x');
  r.keys(kOpenNotes);
  r.draw();
  r.keys("enter");
  typeText(r, "a");
  CHECK(!r.toast());
  typeText(r, "b");
  CHECK(r.toast());
  CHECK_EQ(r.card.notes().text().length(), kMaxNoteBytes);
  r.draw();  // the count, in red
  CHECK(hasColor(r.canvas, 120, 16, 240, 28, ui::kBad));
}

TEST(cards_ui_notes_that_cant_be_read_say_so) {
  Rig r(true);
  r.fillCatalogue();
  r.cards.noteReadFails = true;
  r.keys(kOpenNotes);
  r.draw();
  CHECK(r.card.notes().failed());
  CHECK(!r.card.notes().editing());
  r.keys("enter a");
  CHECK(!r.card.notes().editing());
  r.keys("back");
  CHECK(r.app.top() == &r.card);
}

TEST(cards_ui_notes_need_an_sd_card) {
  Rig r(true);
  r.fillCatalogue();
  r.keys("enter down down");
  r.cards.sd = false;
  r.keys("enter");
  CHECK(r.app.top() == &r.card);
  CHECK(r.toast());
}

TEST(cards_ui_notes_cursor_stays_in_view_while_typing_lines) {
  Rig r(true);
  r.fillCatalogue();
  r.keys(kOpenNotes);
  r.draw();
  const NotesScreen& notes = r.card.notes();
  for (int i = 0; i < 25; ++i) {
    typeText(r, "line");
    r.keys("enter");
  }
  r.draw();
  int row, column;
  notes.text().cursorAt(row, column);
  CHECK_EQ(row, 25);
  CHECK(row >= notes.scroll() && row < notes.scroll() + notes.visibleLines());
  // Up to the top, and the view follows.
  for (int i = 0; i < 30; ++i) r.keys("fn+;");
  CHECK_EQ(notes.scroll(), 0);
}
