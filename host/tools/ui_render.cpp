// Renders UI screens to PNG, for checking layout without flashing the board.
//
//   ui_render <out_dir> [scale]
//
// Each scenario starts a fresh app, plays a key script into it, and saves the frame.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "fake_system.h"
#include "key_script.h"
#include "png_writer.h"
#include "ui/app.h"
#include "ui/canvas.h"
#include "ui/screens.h"
#include "ui/theme.h"

namespace {

struct Scenario {
  const char* name;
  ui::Mode mode;
  const char* keys;
  std::function<void(FakeSystem&)> setUp;
  bool splash = false;
  std::function<void(ui::SplashScreen&)> setUpSplash;
};

// The pages each mode has so far. Mirrors firmware/main/app.
struct ModePages {
  ui::PlaceholderScreen synth{"Perform", "Guitar Synth", "Perform view arrives in phase 2"};
  ui::PlaceholderScreen seq{"Patterns", "Sequencer", "Pattern view arrives in phase 3"};
  ui::PlaceholderScreen lfo{"Slots", "LFO", "LFO slots arrive in phase 4"};
  ui::SystemScreen system;

  void addTo(ui::App& app, ui::Mode mode) {
    switch (mode) {
      case ui::Mode::Sequencer: app.addPage(&seq); break;
      case ui::Mode::Lfo: app.addPage(&lfo); break;
      default: app.addPage(&synth); break;
    }
    app.addPage(&system);
  }
};

bool save(const ui::Canvas& canvas, const std::string& path, int scale) {
  const int w = ui::Canvas::kWidth * scale;
  const int h = ui::Canvas::kHeight * scale;
  std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const ui::Rgb c = ui::paletteRgb(canvas.at(x / scale, y / scale));
      uint8_t* p = &rgb[(static_cast<size_t>(y) * w + x) * 3];
      p[0] = c.r;
      p[1] = c.g;
      p[2] = c.b;
    }
  }
  return png::write(path.c_str(), w, h, rgb);
}

std::vector<Scenario> scenarios() {
  using ui::Mode;
  std::vector<Scenario> list;
  auto add = [&](const char* name, Mode mode, const char* keys,
                 std::function<void(FakeSystem&)> setUp = nullptr) {
    Scenario s;
    s.name = name;
    s.mode = mode;
    s.keys = keys;
    s.setUp = std::move(setUp);
    list.push_back(std::move(s));
  };
  auto addSplash = [&](const char* name, std::function<void(ui::SplashScreen&)> setUp) {
    Scenario s;
    s.name = name;
    s.mode = Mode::GuitarSynth;
    s.keys = "";
    s.splash = true;
    s.setUpSplash = std::move(setUp);
    list.push_back(std::move(s));
  };

  addSplash("splash", [](ui::SplashScreen& s) {
    s.setStatus("Starting Guitar Synth");
    s.setHint("Hold ` for modes and USB device");
  });
  addSplash("splash_errors", [](ui::SplashScreen& s) {
    s.setStatus("Starting Guitar Synth");
    s.addMessage("Restarted by crash, last stage: audio", ui::kBad);
    s.addMessage("DIN failed: ESP_ERR_TIMEOUT");
    s.setHint("Hold ` for modes and USB device");
  });

  add("synth_perform", Mode::GuitarSynth, "");
  add("seq_patterns", Mode::Sequencer, "");
  add("lfo_slots", Mode::Lfo, "");
  add("system", Mode::GuitarSynth, "tab");
  add("system_volume", Mode::GuitarSynth, "tab down inc inc binc", nullptr);
  add("system_host_minichord", Mode::GuitarSynth, "tab",
      [](FakeSystem& f) { f.useHost(true, true); });
  add("system_host_not_midi", Mode::GuitarSynth, "tab",
      [](FakeSystem& f) { f.useHost(true, false); });
  add("system_host_none", Mode::Lfo, "tab", [](FakeSystem& f) {
    f.useHost(false, false);
    f.s.audioRunning = false;
  });
  add("system_scrolled", Mode::GuitarSynth, "tab down down down down down");
  add("diagnostics", Mode::GuitarSynth, "tab down down down down enter");
  add("diagnostics_no_audio", Mode::Lfo, "tab down down down down enter",
      [](FakeSystem& f) { f.s.audioRunning = false; });
  add("confirm_usb_role", Mode::GuitarSynth, "tab enter");
  add("confirm_usb_role_yes", Mode::GuitarSynth, "tab enter right");
  add("mode_menu", Mode::Sequencer, "fn+`");
  add("mode_menu_confirm", Mode::GuitarSynth, "fn+` down enter");
  add("panic_toast", Mode::GuitarSynth, "fn+x");
  add("flasher_confirm", Mode::Sequencer, "fn+b");
  return list;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: ui_render <out_dir> [scale]\n");
    return 2;
  }
  const std::string outDir = argv[1];
  const int scale = argc > 2 ? std::atoi(argv[2]) : 2;

  int failures = 0;
  for (const Scenario& scenario : scenarios()) {
    FakeSystem system;
    system.currentMode = scenario.mode;
    if (scenario.setUp) scenario.setUp(system);
    static ui::Canvas canvas;
    ui::App app(system);
    ModePages pages;
    pages.addTo(app, scenario.mode);
    ui::SplashScreen splash;
    if (scenario.splash) {
      scenario.setUpSplash(splash);
      app.showSplash(&splash);
    }
    uint32_t now = 1000;
    app.tick(now);
    for (const ui::RawKey& key : parseKeys(scenario.keys)) {
      app.handleKey(key);
      now += 50;
      app.tick(now);
    }
    app.draw(canvas);
    const std::string path = outDir + "/" + scenario.name + ".png";
    if (!save(canvas, path, scale)) {
      std::fprintf(stderr, "couldn't write %s\n", path.c_str());
      ++failures;
    } else {
      std::printf("%s\n", path.c_str());
    }
  }
  return failures ? 1 : 0;
}
