#pragma once
// Sistra Cardputer's screens for ui_render: its splash and pages, drawn by the same code as
// the board, with fakes standing in for the board and the audio engine.
#include <sys/stat.h>

#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fake_sistra.h"
#include "fake_system.h"
#include "key_script.h"
#include "sistra/samples_screen.h"
#include "sistra/splash.h"
#include "sistra/system_page.h"
#include "ui/app.h"
#include "ui/canvas.h"
#include "ui/screens.h"

namespace sistra_render {

using Save = std::function<bool(const ui::Canvas&, const std::string&)>;

class FakePool : public sistra::PoolInfo {
 public:
  sistra::PoolSummary poolSummary() const override { return summary; }
  sistra::PoolSummary summary{true, 1730u * 1024u, 6848u * 1024u, 23};
};

struct SplashShot {
  const char* name;
  uint32_t ms;
  bool waiting;
};

inline int renderSplashes(const std::string& outDir, const Save& save) {
  static const SplashShot kShots[] = {
      {"sistra_splash_shake", 330, false},  {"sistra_splash_rings", 640, false},
      {"sistra_splash_name", 900, false},   {"sistra_splash_done", 1500, false},
      {"sistra_splash_waiting", 2000, true},
  };
  int failures = 0;
  for (const SplashShot& shot : kShots) {
    FakeSystem system;
    ui::App app(system, {sistra::kBadge, false, true});
    sistra::SistraSplash splash;
    splash.setStatus("Samples and steps");
    splash.setStart(1000);
    splash.setWaitForKey(shot.waiting);
    app.showSplash(&splash);
    app.tick(1000 + shot.ms);
    static ui::Canvas canvas;
    app.draw(canvas);
    if (!save(canvas, outDir + "/" + shot.name + ".png")) ++failures;
  }
  // Every 50ms of the animation, for a GIF.
  mkdir((outDir + "/sistra_splash_anim").c_str(), 0755);
  for (uint32_t ms = 0; ms <= 1600; ms += 50) {
    FakeSystem system;
    ui::App app(system, {sistra::kBadge, false, true});
    sistra::SistraSplash splash;
    splash.setStatus("Samples and steps");
    splash.setStart(1000);
    app.showSplash(&splash);
    app.tick(1000 + ms);
    static ui::Canvas canvas;
    app.draw(canvas);
    char name[48];
    std::snprintf(name, sizeof(name), "/sistra_splash_anim/frame_%04u.png",
                  static_cast<unsigned>(ms));
    if (!save(canvas, outDir + name)) ++failures;
  }
  return failures;
}

struct PageShot {
  const char* name;
  const char* keys;
  std::function<void(FakeSistra&)> setUp;
};

inline int renderPages(const std::string& outDir, const Save& save) {
  const std::vector<PageShot> shots = {
      {"sistra_system", "fn+8", nullptr},
      {"sistra_system_pool", "fn+8 down down down down", nullptr},
      {"sistra_samples_root", "fn+4", nullptr},
      {"sistra_samples_drums", "fn+4 enter enter down down down enter down", nullptr},
      {"sistra_samples_loading", "fn+4 down down down enter",
       [](FakeSistra& f) { f.holdJobs = true; }},
      {"sistra_samples_half_rate", "fn+4 down q", nullptr},
      {"sistra_samples_no_card", "fn+4", [](FakeSistra& f) { f.sd = false; }},
  };
  int failures = 0;
  for (const PageShot& shot : shots) {
    FakeSystem system;
    system.s.freeHeap = 118 * 1024;
    system.s.minFreeHeap = 96 * 1024;
    system.s.cpuPeak = 38;
    auto fake = std::make_unique<FakeSistra>();
    fillCard(*fake);
    if (shot.setUp) shot.setUp(*fake);
    FakePool pool;
    ui::App app(system, {sistra::kBadge, false, true});
    ui::PlaceholderScreen patterns("Patterns", "Patterns", "All 16 tracks");
    auto samples = std::make_unique<sistra::SamplesScreen>(*fake);
    sistra::SystemPage systemPage(&pool);
    for (int i = 0; i < 3; ++i) app.addPage(&patterns);
    app.addPage(samples.get());
    for (int i = 0; i < 3; ++i) app.addPage(&patterns);
    app.addPage(&systemPage);
    uint32_t now = 1000;
    app.tick(now);
    for (const ui::RawKey& key : parseKeys(shot.keys)) {
      app.handleKey(key);
      now += 50;
      app.tick(now);
    }
    static ui::Canvas canvas;
    app.draw(canvas);
    if (!save(canvas, outDir + "/" + shot.name + ".png")) ++failures;
  }
  return failures;
}

inline int renderAll(const std::string& outDir, const Save& save) {
  return renderSplashes(outDir, save) + renderPages(outDir, save);
}

}  // namespace sistra_render
