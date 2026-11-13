#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "../tools/fake_cards.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "cards/local_files.h"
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
  FakeSystem system;
  ui::App app{system, {kBadge, false, false}};
  WriteScreen write{cards};
  FilesScreen files{cards, write};
  ComputerScreen computer{cards};
  SystemPage systemPage;
  ui::Canvas canvas;
  uint32_t now = 1000;

  Rig() {
    app.addPage(&files);
    app.addPage(&computer);
    app.addPage(&systemPage);
    cards.addFile("Chord Blimey.uf2", 262144);
    cards.addFile("Simple MIDI.UF2", 1572864);
    cards.addFile("Sample Slicer.uf2", 16777216);
    app.tick(now);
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
  CHECK_EQ(r.app.page(), 0);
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
  CHECK_EQ(r.app.page(), 1);
  r.draw();
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  r.draw();
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(cards_ui_computer_restart_needs_a_computer) {
  Rig r;
  r.keys("tab down enter");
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
  r.keys("tab down enter");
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

TEST(cards_ui_system_sd_test) {
  Rig r;
  r.keys("tab tab down enter");
  CHECK_EQ(r.system.sdTests, 1);
  CHECK(r.toast());
}

TEST(cards_ui_system_flasher_asks) {
  Rig r;
  // Brightness, SD card, then past the info rows to Flash mode.
  r.keys("tab tab down down down enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("enter");  // No
  CHECK(!r.system.flasherRequested);
  r.keys("enter right enter");
  CHECK(r.system.flasherRequested);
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
