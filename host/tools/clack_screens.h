#pragma once
// Clackputer's screens for ui_render, drawn by the same code as the board.
#include <sys/stat.h>

#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

#include "clack/splash.h"
#include "clack/theme.h"
#include "fake_clack.h"

namespace clack_screens {

using Save = std::function<bool(const ui::Canvas&, const std::string&)>;

inline int renderSplash(const std::string& outDir, const Save& save) {
  int failures = 0;
  const auto shot = [&](uint32_t ms, bool waiting, const std::string& path) {
    FakeSystem system;
    ui::App app(system, clack::kAppOptions);
    clack::ClackSplash splash;
    splash.setStart(1000);
    splash.setWaitForKey(waiting);
    app.showSplash(&splash);
    app.tick(1000 + ms);
    static ui::Canvas canvas;
    app.draw(canvas);
    if (!save(canvas, outDir + path)) ++failures;
  };
  shot(400, false, "/clack_splash_pressed.png");
  shot(1300, false, "/clack_splash_done.png");
  shot(2000, true, "/clack_splash_waiting.png");
  // Every 25ms of the animation, for a GIF.
  mkdir((outDir + "/clack_splash_anim").c_str(), 0755);
  for (uint32_t ms = 0; ms <= 1500; ms += 25) {
    char name[48];
    std::snprintf(name, sizeof(name), "/clack_splash_anim/frame_%04u.png", static_cast<unsigned>(ms));
    shot(ms, false, name);
  }
  return failures;
}

// A song part of the way through: loops playing, muted, soloed and being played into.
inline void playSong(ClackUi& c) {
  using clack::LoopParam;
  c.record(0, "z zx  z ");
  c.wait(1000);
  c.record(1, "a ssa sd");
  c.rig.params.set(1, LoopParam::Kit, 2);
  c.rig.params.set(1, LoopParam::Level, 60);
  c.record(2, "  q   w ");
  c.rig.params.set(2, LoopParam::Kit, 3);
  c.rig.params.set(3, LoopParam::Length, 1);
  c.record(3, "p oi");
  c.rig.params.set(3, LoopParam::Level, 45);
  c.rig.params.set(3, LoopParam::Echo, 40);
  c.record(4, "t  t  t  t  ty  ");
  c.rig.params.set(4, LoopParam::Kit, 5);
  c.wait(300);
}

struct Shot {
  const char* name;
  std::function<void(ClackUi&)> setUp;
};

inline int renderAll(const std::string& outDir, const Save& save) {
  using clack::LoopParam;
  using clack::SongParam;
  static const Shot kShots[] = {
      {"clack_loops_new", [](ClackUi&) {}},
      {"clack_loops_armed", [](ClackUi& c) { c.keys("1"); c.wait(500); }},
      {"clack_loops_recording", [](ClackUi& c) { c.keys("1 z"); c.wait(480); c.keys("a"); }},
      {"clack_loops_playing", [](ClackUi& c) { playSong(c); c.keys("shift+2"); c.wait(400); }},
      {"clack_loops_overdub",
       [](ClackUi& c) { playSong(c); c.keys("fn+q shift+2 6 3"); c.wait(1700); c.press("w"); }},
      {"clack_loops_solo", [](ClackUi& c) { playSong(c); c.keys("fn+1 fn+4"); c.wait(300); }},
      {"clack_loops_volume", [](ClackUi& c) { playSong(c); c.keys("dec dec"); }},
      {"clack_loops_punch", [](ClackUi& c) { playSong(c); c.press("."); c.wait(100); }},
      {"clack_loops_flags", [](ClackUi& c) { playSong(c); c.keys("fn+q \\"); c.wait(1700); }},
      {"clack_loop", [](ClackUi& c) { playSong(c); c.keys("enter"); }},
      {"clack_loop_effects",
       [](ClackUi& c) {
         playSong(c);
         c.rig.params.set(4, LoopParam::Ring, 55);
         c.rig.params.set(4, LoopParam::Filter, 1);
         c.keys("enter down down down down down down down down");
       }},
      {"clack_mixer", [](ClackUi& c) { playSong(c); c.keys("shift+2 tab tab"); c.wait(600); }},
      {"clack_mixer_sends", [](ClackUi& c) { playSong(c); c.keys("fn+4 left tab tab down"); c.wait(700); }},
      {"clack_master", [](ClackUi& c) { playSong(c); c.keys("tab tab tab"); }},
      {"clack_song", [](ClackUi& c) { playSong(c); c.keys("tab tab tab tab"); }},
      {"clack_song_midi",
       [](ClackUi& c) {
         playSong(c);
         c.keys("tab tab tab tab");
         for (int i = 0; i < 14; ++i) c.keys("down");
       }},
      {"clack_songs",
       [](ClackUi& c) {
         playSong(c);
         c.songs.save(0, "kettle");
         c.songs.save(1, "light switches");
         c.songs.save(4, "dock at night");
         c.keys("tab tab tab tab up up up enter");
       }},
      {"clack_songs_name",
       [](ClackUi& c) { playSong(c); c.keys("tab tab tab tab up up enter enter t i d e"); }},
      {"clack_songs_stop",
       [](ClackUi& c) { playSong(c); c.keys("tab tab tab tab up up enter enter t i d e enter"); }},
      {"clack_system", [](ClackUi& c) { c.keys("tab tab tab tab tab"); }},
      {"clack_system_end",
       [](ClackUi& c) {
         c.keys("tab tab tab tab tab");
         for (int i = 0; i < 12; ++i) c.keys("down");
       }},
      {"clack_manual", [](ClackUi& c) { c.keys("fn+h"); }},
  };
  clack::applyTheme();
  int failures = renderSplash(outDir, save);
  for (const Shot& shot : kShots) {
    auto c = std::make_unique<ClackUi>();
    shot.setUp(*c);
    c->draw();
    if (!save(c->canvas, outDir + "/" + shot.name + ".png")) ++failures;
  }
  ui::resetTheme();
  return failures;
}

}  // namespace clack_screens
