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
#include "sistra_demo.h"
#include "fake_system.h"
#include "key_script.h"
#include "sistra/pages.h"
#include "sistra/record_screen.h"
#include "sistra/samples_screen.h"
#include "sistra/studio.h"
#include "sistra/theme.h"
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
    ui::App app(system, {sistra::kBadge, false, true, ui::Manual::Sistra});
    sistra::SistraSplash splash;
    splash.setStatus("Portative Sampler");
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
    ui::App app(system, {sistra::kBadge, false, true, ui::Manual::Sistra});
    sistra::SistraSplash splash;
    splash.setStatus("Portative Sampler");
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

// Every page, as the firmware sets them up, on the fake board.
struct Rig {
  Rig()
      : fake(new FakeSistra),
        studio(*fake),
        pads(studio),
        patterns(studio, pads),
        steps(studio, pads),
        sound(studio),
        samples(*fake),
        record(studio),
        mixer(studio),
        project(studio),
        systemPage(&pool),
        app(system, {sistra::kBadge, false, true, ui::Manual::Sistra}) {
    system.s.freeHeap = 118 * 1024;
    system.s.minFreeHeap = 96 * 1024;
    system.s.cpuPeak = 38;
    samples.setTarget(&studio);
    app.addPage(&patterns);
    app.addPage(&steps);
    app.addPage(&sound);
    app.addPage(&samples);
    app.addPage(&record);
    app.addPage(&mixer);
    app.addPage(&project);
    app.addPage(&systemPage);
  }
  void keys(const char* script) {
    for (const ui::RawKey& key : parseKeys(script)) {
      app.handleKey(key);
      now += 50;
      tick();
    }
  }
  void tick() {
    studio.tick(now);
    app.tick(now);
  }
  // Plays `sixteenths` sixteenth notes' worth of the project.
  void play(int sixteenths) {
    sistra::PlayerCommand c;
    c.type = sistra::PlayerCommand::Play;
    fake->send(c);
    const int frames = sixteenths * 32000 * 60 * 100 /
                       (static_cast<int>(fake->project().bpmHundredths) * 4);
    fake->run(frames / sistra::kBlockFrames);
  }

  FakeSystem system;
  FakePool pool;
  std::unique_ptr<FakeSistra> fake;
  sistra::Studio studio;
  sistra::PadsScreen pads;
  sistra::PatternsScreen patterns;
  sistra::StepsScreen steps;
  sistra::SoundScreen sound;
  sistra::SamplesScreen samples;
  sistra::RecordScreen record;
  sistra::MixerScreen mixer;
  sistra::ProjectScreen project;
  sistra::SystemPage systemPage;
  ui::App app;
  uint32_t now = 1000;
};

struct PageShot {
  const char* name;
  const char* keys;
  std::function<void(Rig&)> setUp;
  bool demo = true;
};

inline int renderPages(const std::string& outDir, const Save& save) {
  const std::vector<PageShot> shots = {
      {"sistra_system", "fn+8", nullptr, false},
      {"sistra_manual", "fn+h", nullptr, false},
      {"sistra_system_pool", "fn+8 down down down down", nullptr, false},
      {"sistra_samples_root", "fn+4", nullptr, false},
      {"sistra_samples_drums", "fn+4 enter enter down down down enter down", nullptr, false},
      {"sistra_samples_loading", "fn+4 down down down enter",
       [](Rig& r) { r.fake->holdJobs = true; }, false},
      {"sistra_samples_half_rate", "fn+4 down q q", nullptr, false},
      {"sistra_samples_no_card", "fn+4", [](Rig& r) { r.fake->sd = false; }, false},
      {"sistra_patterns_empty", "", nullptr, false},
      {"sistra_patterns", "down", [](Rig& r) { r.play(6); }},
      {"sistra_patterns_queued", "= =", [](Rig& r) { r.play(9); }},
      {"sistra_pads", "p", [](Rig& r) { r.play(3); }},
      {"sistra_pads_recording", "p enter", [](Rig& r) { r.play(3); }},
      {"sistra_steps", "fn+2 right right right right", nullptr},
      {"sistra_steps_hats", "fn+2 ] ] right right right right right right right right right right "
                            "right right right x", [](Rig& r) { r.play(5); }},
      {"sistra_steps_lock", "fn+2 ] right right right right right right right right right right "
                            "right right right right right l l l l l l l l l", nullptr},
      {"sistra_steps_lock_cutoff", "fn+2 ] ] ] ] ] ] right right right right right right right "
                                   "right l", nullptr},
      {"sistra_steps_long_track", "fn+2 ] ] ] ] ] k", nullptr},
      {"sistra_sound", "fn+3", nullptr},
      {"sistra_sound_pad", "fn+3 ] ] ] ] ] down down down down down down", nullptr},
      {"sistra_sound_filter", "fn+3 ] ] ] ] ] down down down down down down down down down down "
                              "down down down down down", nullptr},
      {"sistra_sound_trim", "fn+3 down down down 1 = = = = z z", nullptr},
      {"sistra_sound_start", "fn+3 ] ] ] ] ] ] down down down", nullptr},
      {"sistra_sound_end", "fn+3 ] ] ] ] ] ] down down down down", nullptr},
      {"sistra_sound_end_zoom", "fn+3 ] ] ] ] ] ] down down down z z down", nullptr},
      {"sistra_sound_crop", "fn+3 down down down 1 down 7 down enter", nullptr},
      // The modulation rows: a pad with an LFO on its cutoff, a filter envelope and tilt.
      {"sistra_sound_mod", "fn+3 ] ] ] ] ] down down down down down down down down down down down down down down down down down down down down down down down = = down down = = down = down binc binc binc down "
                           "binc binc binc binc down down down = down binc binc binc binc binc", nullptr},
      {"sistra_record", "fn+5", [](Rig& r) { r.fake->hum(3, 9000); }},
      {"sistra_record_waiting", "fn+5 down down = up up enter", nullptr},
      {"sistra_record_recording", "", [](Rig& r) {
         r.app.setPage(sistra::kRecordPage);
         r.keys("enter");
         r.fake->hum(1500, 20000);
       }},
      {"sistra_record_saved", "", [](Rig& r) {
         r.app.setPage(sistra::kRecordPage);
         r.keys("enter");
         r.fake->hum(1500, 12000);
         r.keys("enter");
         r.fake->finishRecording();
       }},
      {"sistra_mixer", "fn+6", nullptr},
      {"sistra_mixer_fx", "fn+6 down down down", nullptr},
      {"sistra_project", "fn+7", nullptr},
      {"sistra_project_open", "fn+7 down down down down down down down down down down enter",
       [](Rig& r) {
         r.studio.save("harbour");
         r.studio.save("tide clock");
       }},
  };
  int failures = 0;
  for (const PageShot& shot : shots) {
    auto rig = std::make_unique<Rig>();
    if (shot.demo) {
      fillDemo(*rig->fake, rig->studio);
    } else {
      fillCard(*rig->fake);
    }
    if (shot.setUp) shot.setUp(*rig);
    rig->tick();
    rig->keys(shot.keys);
    for (int i = 0; i < 2; ++i) {
      rig->now += 50;
      rig->tick();
    }
    static ui::Canvas canvas;
    rig->app.draw(canvas);
    if (!save(canvas, outDir + "/" + shot.name + ".png")) ++failures;
  }
  return failures;
}

// In Sistra's colours, then back to the default for whatever's drawn next.
inline int renderAll(const std::string& outDir, const Save& save) {
  sistra::applyTheme();
  const int failures = renderSplashes(outDir, save) + renderPages(outDir, save);
  ui::resetTheme();
  return failures;
}

}  // namespace sistra_render
