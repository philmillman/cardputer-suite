// Clackputer's pages, keys and songs, driven by key scripts on a fake board.
#include <cstring>
#include <memory>
#include <string>

#include "../tools/fake_clack.h"
#include "clack/splash.h"
#include "clack/theme.h"
#include "test.h"

using namespace clack;

namespace {

std::unique_ptr<ClackUi> ui8() { return std::make_unique<ClackUi>(); }

int level(const ClackUi& c, int loop) { return c.rig.params.get(loop, LoopParam::Level); }

bool toasted(ClackUi& c) {
  // A toast's box is drawn over the bottom of the page.
  c.draw();
  const ui::Canvas with = c.canvas;
  c.wait(3000);
  c.draw();
  return std::memcmp(with.pixels() + 113 * 240, c.canvas.pixels() + 113 * 240, 16 * 240) != 0;
}

}  // namespace

TEST(clack_the_key_player_sorts_keys_by_what_theyre_for) {
  KeyPlayer player;
  Command c;
  const auto press = [&](const char* word) { return player.key(ClackUi::eventFor(word), c); };
  const auto release = [&](const char* word) {
    KeyEvent e = ClackUi::eventFor(word);
    e.pressed = false;
    return player.key(e, c);
  };
  CHECK(!press("a"));  // nothing plays until a page says so
  player.setFocus(Focus::Loops);
  CHECK(press("a") && c.type == Command::PadOn && c.index == padForKey('a') && c.value == kPlainVelocity);
  CHECK(release("a") && c.type == Command::PadOff && c.index == padForKey('a'));
  CHECK(!release("a"));
  CHECK(press("shift+q") && c.type == Command::PadOn && c.value == kAccentVelocity);
  CHECK(press("ctrl+w") && c.type == Command::RollOn && c.value == static_cast<int>(Roll::Eighths));
  CHECK(press("opt+e") && c.type == Command::RollOn && c.value == static_cast<int>(Roll::Sixteenths));
  CHECK(press("alt+r") && c.type == Command::RollOn && c.value == static_cast<int>(Roll::ThirtySeconds));
  CHECK(press("3") && c.type == Command::Tap && c.index == 2);
  CHECK(!press("shift+3"));
  CHECK(!press("fn+3"));
  CHECK(!press("9"));
  CHECK(press("0") && c.type == Command::TapTempo);
  CHECK(press("space") && c.type == Command::PlayStop);
  CHECK(!press("fn+q"));
  CHECK(press(",") && c.type == Command::PunchOn && c.index == static_cast<int>(Punch::Stutter));
  CHECK(!press("fn+;"));

  // On the settings pages the arrows are the page's and digits only pick a loop.
  player.setFocus(Focus::Pads);
  CHECK(press("3") && c.type == Command::Select && c.index == 2);
  CHECK(!press("."));
  // What went down before still comes up, on any page.
  CHECK(release(",") && c.type == Command::PunchOff);
  player.setFocus(Focus::None);
  CHECK(release("w") && c.type == Command::PadOff);
  CHECK(!press("a"));
  CHECK(!press("space"));
}

TEST(clack_playing_a_loop_from_the_keys) {
  auto c = ui8();
  c->record(0, "z a z a ");
  CHECK(c->rig.looper.state(0) == LoopState::Playing);
  CHECK(c->rig.looper.hasTempo());
  CHECK_EQ(c->rig.looper.hitCount(), 4);
  c->keys("space");
  CHECK(!c->rig.looper.playing());
  c->keys("del");
  CHECK_EQ(c->rig.looper.hitCount(), 0);
}

TEST(clack_loops_page_keys) {
  auto c = ui8();
  c->record(0, "z a z a ");
  c->keys("dec dec");
  CHECK_EQ(level(*c, 0), 65);
  c->keys("shift+inc");
  CHECK_EQ(level(*c, 0), 85);
  c->keys("] ]");
  CHECK_EQ(c->rig.params.get(0, LoopParam::Kit), 2);
  c->keys("[ [ [");
  CHECK_EQ(c->rig.params.get(0, LoopParam::Kit), kKits - 1);
  c->keys("shift+2 fn+3");
  CHECK_EQ(c->rig.params.get(1, LoopParam::Mute), 1);
  CHECK_EQ(c->rig.params.get(2, LoopParam::Solo), 1);
  CHECK_EQ(c->app.page(), kLoopsPage);  // Fn and a digit isn't a page here
  c->keys("shift+2 fn+3");
  CHECK_EQ(c->rig.params.get(1, LoopParam::Mute), 0);
  CHECK_EQ(c->rig.params.get(2, LoopParam::Solo), 0);
  c->keys("fn+q");
  CHECK_EQ(c->rig.params.get(SongParam::Quantize), 1);
  CHECK(toasted(*c));
  c->keys("\\ 9");
  CHECK_EQ(c->rig.params.get(SongParam::Pitched), 1);
  CHECK_EQ(c->rig.params.get(SongParam::Metronome), 1);
  // Picking a loop doesn't arm it.
  c->keys("fn+right fn+down");
  CHECK_EQ(c->rig.looper.selected(), 5);
  CHECK(c->rig.looper.state(5) == LoopState::Empty);
  c->keys("fn+up fn+left");
  CHECK_EQ(c->rig.looper.selected(), 0);
  // Clear, and back with undo.
  c->keys("fn+del");
  CHECK(c->rig.looper.state(0) == LoopState::Empty);
  c->keys("del");
  CHECK(c->rig.looper.state(0) == LoopState::Playing);
  // Held effects.
  c->press("/");
  c->wait(20);
  CHECK(c->rig.looper.punch() == Punch::Reverse);
  c->release("/");
  c->wait(20);
  CHECK(c->rig.looper.punch() == Punch::None);
  c->keys("fn+x");
  CHECK_EQ(c->system.panics, 1);
  c->keys("fn+h");
  CHECK(std::strcmp(c->app.top()->title(), "Manual") == 0);
}

TEST(clack_every_page_has_the_loops_settings_or_the_songs) {
  auto c = ui8();
  c->keys("fn+right enter");
  CHECK_EQ(c->app.page(), kLoopPage);
  CHECK(std::strcmp(c->app.top()->title(), "loop 2") == 0);
  // Down the whole list, putting each setting up a step.
  int before[kLoopParams];
  for (int p = 0; p < kLoopParams; ++p) {
    before[p] = c->rig.params.get(1, static_cast<LoopParam>(p));
    if (before[p] == info(static_cast<LoopParam>(p)).max) --before[p];
    c->rig.params.set(1, static_cast<LoopParam>(p), before[p]);
  }
  for (int p = 0; p < kLoopParams; ++p) c->keys("right down");
  for (int p = 0; p < kLoopParams; ++p) CHECK(c->rig.params.get(1, static_cast<LoopParam>(p)) > before[p]);
  // The last row asks, then puts them back.
  c->keys("enter");
  CHECK(c->app.top()->overlay());
  c->keys("right enter");
  CHECK_EQ(c->rig.params.get(1, LoopParam::Pitch), 0);
  CHECK_EQ(c->rig.params.get(1, LoopParam::Mute), 1);  // still muted: that isn't its sound
  // Pads play here, and digits pick a loop without touching it.
  const uint32_t strikes = c->rig.looper.strikes(1);
  c->keys("a");
  CHECK_EQ(c->rig.looper.strikes(1), strikes + 1);
  c->keys("4");
  CHECK_EQ(c->rig.looper.selected(), 3);
  CHECK(c->rig.looper.state(3) == LoopState::Empty);
  CHECK(std::strcmp(c->app.top()->title(), "loop 4") == 0);

  int song[kSongParams];
  for (int p = 0; p < kSongParams; ++p) {
    song[p] = c->rig.params.get(static_cast<SongParam>(p));
    if (song[p] == info(static_cast<SongParam>(p)).max) {
      c->rig.params.set(static_cast<SongParam>(p), --song[p]);
    }
  }
  c->keys("tab tab");
  CHECK_EQ(c->app.page(), kMasterPage);
  for (int i = 0; i < 15; ++i) c->keys("right down");
  c->keys("tab");
  CHECK_EQ(c->app.page(), kSongPage);
  for (int i = 0; i < 15; ++i) c->keys("right down");
  for (int p = 0; p < kSongParams; ++p) {
    if (c->rig.params.get(static_cast<SongParam>(p)) <= song[p]) std::printf("  song setting %d didn't move\n", p);
    CHECK(c->rig.params.get(static_cast<SongParam>(p)) > song[p]);
  }
  c->keys("tab");
  CHECK_EQ(c->app.page(), kSystemPage);
  c->keys("tab");
  CHECK_EQ(c->app.page(), kLoopsPage);
}

TEST(clack_mixer_keys) {
  auto c = ui8();
  c->keys("tab tab right right dec");
  CHECK_EQ(c->app.page(), kMixerPage);
  CHECK_EQ(c->rig.looper.selected(), 2);
  CHECK_EQ(level(*c, 2), 70);
  c->keys("down right right");
  CHECK_EQ(c->rig.params.get(2, LoopParam::Echo), 10);
  CHECK_EQ(c->rig.looper.selected(), 2);
  c->keys("down right down left");
  CHECK_EQ(c->rig.params.get(2, LoopParam::Reverb), 5);
  CHECK_EQ(c->rig.params.get(SongParam::Level), 70);
  c->keys("shift+3 enter");
  CHECK_EQ(c->rig.params.get(2, LoopParam::Mute), 1);
  CHECK_EQ(c->app.page(), kLoopPage);
}

TEST(clack_songs_save_open_rename_and_delete) {
  auto c = ui8();
  c->record(0, "z a z a ");
  // The first save asks where, for a name, and to stop the music.
  c->keys("tab tab tab tab up up enter");
  CHECK(std::strcmp(c->app.top()->title(), "songs") == 0);
  c->keys("enter t i d e enter");
  CHECK(c->app.top()->overlay());
  CHECK(!c->songs.used(0));
  CHECK(c->rig.looper.playing());
  c->keys("right enter");
  CHECK(c->songs.used(0));
  CHECK(std::strcmp(c->songs.name(0), "tide") == 0);
  CHECK(!c->rig.looper.playing());
  CHECK(!c->songs.changed());
  CHECK(c->board.writtenWhileHeld);
  CHECK_EQ(c->board.held, 0);

  // A new song, which leaves that one where it is.
  c->keys("back down enter right enter");
  CHECK_EQ(c->app.page(), kLoopsPage);
  CHECK_EQ(c->rig.looper.hitCount(), 0);
  CHECK_EQ(c->songs.current(), -1);
  c->record(1, "q q q ");
  c->keys("space");
  CHECK(c->songs.changed());
  // Opening asks before losing it.
  c->keys("tab tab tab tab up up enter down up enter");
  CHECK(c->app.top()->overlay());
  c->keys("right enter");
  CHECK_EQ(c->app.page(), kLoopsPage);
  CHECK_EQ(c->rig.looper.hitCount(), 4);
  CHECK_EQ(c->songs.current(), 0);

  c->keys("tab tab tab tab enter n s enter");
  CHECK(std::strcmp(c->songs.name(0), "tides") == 0);
  c->keys("del");
  CHECK(c->app.top()->overlay());
  c->keys("right enter");
  CHECK(!c->songs.used(0));
  CHECK_EQ(c->board.files.count("clack-01.clk"), 0);
}

TEST(clack_the_song_in_hand_is_there_at_the_next_start) {
  auto c = ui8();
  c->record(0, "z a z a ");
  c->wait(5000);
  CHECK_EQ(c->board.writes, 0);  // not while it plays
  c->keys("space");
  c->wait(2000);
  CHECK_EQ(c->board.writes, 0);
  c->wait(2000);
  CHECK_EQ(c->board.writes, 1);
  c->wait(6000);
  CHECK_EQ(c->board.writes, 1);  // once
  // A loop waiting for its first hit isn't disarmed by it.
  c->keys("2");
  c->rig.params.set(0, LoopParam::Echo, 30);
  c->wait(6000);
  CHECK(c->rig.looper.state(1) == LoopState::Armed);
  c->keys("2");
  c->wait(4000);
  CHECK_EQ(c->board.writes, 2);

  auto next = ui8();
  next->board.files = c->board.files;
  next->songs.begin();
  next->wait(20);
  CHECK_EQ(next->rig.looper.hitCount(), 4);
  CHECK_EQ(next->rig.params.get(0, LoopParam::Echo), 30);
  CHECK(!next->rig.looper.playing());
  CHECK(!next->songs.changed());
}

TEST(clack_a_full_board_or_a_damaged_song_says_so_and_changes_nothing) {
  auto c = ui8();
  c->record(0, "z a z a ");
  CHECK(c->songs.save(3, "one"));
  c->board.full = true;
  CHECK(!c->songs.save(4, "two"));
  CHECK(std::strcmp(c->songs.error(), "Couldn't save it") == 0);
  CHECK(!c->songs.used(4));
  CHECK_EQ(c->songs.current(), 3);
  std::vector<uint8_t>& file = c->board.files["clack-04.clk"];
  file.resize(file.size() - 3);
  c->rig.params.set(SongParam::Sweep, 20);
  CHECK(!c->songs.open(3));
  CHECK_EQ(c->rig.params.get(SongParam::Sweep), 20);
  CHECK_EQ(c->rig.looper.hitCount(), 4);
  CHECK_EQ(c->board.held, 0);
}

TEST(clack_loop_states_can_be_told_apart_without_colour) {
  // Each state's ring, as light and dark: no two the same.
  const auto shot = [](const char* keys, int waitMs, bool record) {
    auto c = ui8();
    if (record) {
      c->record(0, "z   a   ");
      c->keys("space");
    }
    c->keys(keys);
    c->wait(waitMs);
    c->draw();
    std::vector<bool> light;
    for (int y = 34; y < 84; ++y) {
      for (int x = 0; x < 60; ++x) {
        light.push_back(ui::paletteRgb(c->canvas.at(x, y)).g > 0x60);
      }
    }
    return light;
  };
  applyTheme();
  const std::vector<std::vector<bool>> shots = {
      shot("fn+right fn+left", 0, false),  // empty
      shot("1", 400, false),               // armed
      shot("1 z", 400, false),             // recording
      shot("fn+right fn+left", 0, true),   // stopped
      shot("space 1", 100, true),          // overdubbing
      shot("shift+1", 0, true),            // muted
      shot("fn+1", 0, true),               // soloed
      shot("fn+2", 0, true),               // another is
  };
  ui::resetTheme();
  for (size_t a = 0; a < shots.size(); ++a) {
    for (size_t b = a + 1; b < shots.size(); ++b) {
      int different = 0;
      for (size_t i = 0; i < shots[a].size(); ++i) different += shots[a][i] != shots[b][i];
      if (different < 20) std::printf("  states %zu and %zu look alike\n", a, b);
      CHECK(different >= 20);
    }
  }
}

TEST(clack_the_theme_is_only_greys) {
  applyTheme();
  for (int i = 0; i <= ui::kInfoDim; ++i) {
    const ui::Rgb c = ui::paletteRgb(static_cast<uint8_t>(i));
    CHECK(c.r == c.g && c.g == c.b);
  }
  // The splash uses no colour past them.
  FakeSystem system;
  ui::App app(system, kAppOptions);
  ClackSplash splash;
  splash.setStart(0);
  app.showSplash(&splash);
  auto canvas = std::make_unique<ui::Canvas>();
  for (uint32_t t = 1; t < 1600; t += 25) {
    app.tick(t);
    app.draw(*canvas);
    for (int n = 0; n < 240 * 135; ++n) CHECK(canvas->pixels()[n] <= ui::kInfoDim);
  }
  ui::resetTheme();
}
