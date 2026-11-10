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

#include "fake_seq.h"
#include "fake_synth.h"
#include "fake_system.h"
#include "key_script.h"
#include "png_writer.h"
#include "ui/app.h"
#include "ui/canvas.h"
#include "ui/device_store.h"
#include "ui/guitar_screens.h"
#include "ui/guitar_synth.h"
#include "ui/lfo_mode.h"
#include "ui/lfo_screens.h"
#include "ui/profiles.h"
#include "ui/screens.h"
#include "ui/setups.h"
#include "ui/seq_mode.h"
#include "ui/seq_screens.h"
#include "ui/theme.h"

namespace {

// The repo's device charts, from host/.
ui::FolderDeviceStore gDevices;

int deviceIndex(const char* name) {
  for (int i = 0; i < gDevices.deviceCount(); ++i) {
    if (std::strcmp(gDevices.deviceName(i), name) == 0) return i;
  }
  return -1;
}

struct Scenario {
  const char* name;
  ui::Mode mode;
  const char* keys;
  std::function<void(FakeSystem&)> setUp;
  bool splash = false;
  uint32_t splashMs = 2000;  // how far into the animation
  std::function<void(ui::SplashScreen&)> setUpSplash;
  std::function<void(FakeSynth&, ui::GuitarSynth&)> setUpSynth;
  std::function<void(ui::SeqMode&)> setUpSeq;
  std::function<void(ui::LfoMode&)> setUpLfo;
};

// The pages each mode has so far. Mirrors firmware/main/app.
struct ModePages {
  FakeSynth backend;
  ui::GuitarSynth guitar{backend};
  ui::PerformScreen perform{guitar};
  ui::SoundScreen sound{guitar};
  ui::GuitarSetupScreen setup{guitar};
  ui::LearnScreen learn{guitar};
  ui::MonitorScreen monitor{guitar};
  ui::KeysScreen keys{guitar};
  seq::Project project;
  FakeSeq seqBackend;
  seq::Sequencer sequencer{project, seqBackend};
  ui::SeqMode seqMode{project, sequencer, seqBackend};
  ui::PatternsScreen patterns{seqMode};
  ui::StepsScreen steps{seqMode};
  ui::TrackScreen track{seqMode};
  ui::ProjectScreen projectPage{seqMode};
  seq::Project lfoProject;
  FakeSeq lfoBackend;
  seq::Sequencer lfoSequencer{lfoProject, lfoBackend};
  ui::LfoMode lfoMode{lfoProject, lfoSequencer, lfoBackend};
  ui::LfoPickerScreen lfoPicker{lfoMode};
  ui::LfoSlotsScreen lfoSlots{lfoMode, lfoPicker};
  ui::LfoEditScreen lfoEdit{lfoMode, lfoPicker};
  ui::LfoScopeScreen lfoScope{lfoMode};
  ui::LfoClockScreen lfoClock{lfoMode};
  ui::SystemScreen system;

  void addTo(ui::App& app, ui::Mode mode) {
    switch (mode) {
      case ui::Mode::Sequencer:
        app.addPage(&patterns);
        app.addPage(&steps);
        app.addPage(&track);
        app.addPage(&projectPage);
        break;
      case ui::Mode::Lfo:
        app.addPage(&lfoSlots);
        app.addPage(&lfoEdit);
        app.addPage(&lfoScope);
        app.addPage(&lfoClock);
        break;
      default:
        app.addPage(&perform);
        app.addPage(&sound);
        app.addPage(&setup);
        app.addPage(&learn);
        app.addPage(&monitor);
        app.addPage(&keys);
        break;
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
  // The animation, a frame every 50ms, for checking the motion.
  static char frameNames[33][24];
  for (int i = 0; i <= 32; ++i) {
    std::snprintf(frameNames[i], sizeof(frameNames[i]), "splash_t%04d", i * 50);
    addSplash(frameNames[i], [](ui::SplashScreen& s) {
      s.setStatus("Starting Guitar Synth");
      s.setHint("Hold ` for modes and USB device");
    });
    list.back().splashMs = static_cast<uint32_t>(i * 50);
  }
  addSplash("splash_waiting", [](ui::SplashScreen& s) {
    s.setStatus("Guitar Synth");
    s.setWaitForKey(true);
  });
  addSplash("splash_waiting_errors", [](ui::SplashScreen& s) {
    s.setStatus("Guitar Synth");
    s.addMessage("DIN failed: ESP_ERR_TIMEOUT");
    s.setWaitForKey(true);
  });
  addSplash("splash_errors", [](ui::SplashScreen& s) {
    s.setStatus("Starting Guitar Synth");
    s.addMessage("Restarted by crash, last stage: audio", ui::kBad);
    s.addMessage("DIN failed: ESP_ERR_TIMEOUT");
    s.setHint("Hold ` for modes and USB device");
  });

  auto addSynth = [&](const char* name, const char* keys,
                      std::function<void(FakeSynth&, ui::GuitarSynth&)> setUp) {
    add(name, Mode::GuitarSynth, keys);
    list.back().setUpSynth = std::move(setUp);
  };
  auto strum = [](FakeSynth& b, ui::GuitarSynth&) { b.strum(); };

  addSynth("synth_perform", "", strum);
  addSynth("synth_perform_idle", "", nullptr);
  addSynth("synth_perform_user_edited", "", [](FakeSynth& b, ui::GuitarSynth& g) {
    b.strum();
    g.selectFactory(10);
    g.setMacro(synth::Macro::Glide, 40);
    g.saveUser(2, "Mud Lead");
    g.setMacro(synth::Macro::Brightness, 70);
  });
  addSynth("synth_preset_list", "enter down down down", nullptr);
  addSynth("synth_sound", "tab inc inc inc", nullptr);
  addSynth("synth_sound_bottom", "tab down down down down down down down down down down down",
           nullptr);
  addSynth("synth_sound_user", "tab down down down down down down down down down down down down",
           [](FakeSynth&, ui::GuitarSynth& g) {
             g.selectFactory(11);
             g.saveUser(0, "Acid Mud");
             g.setMacro(synth::Macro::Resonance, 80);
           });
  addSynth("synth_save_as", "tab down down down down down down down down down down down enter",
           nullptr);
  addSynth("synth_guitar", "tab tab", strum);
  addSynth("synth_learn", "fn+4 down down down enter", [](FakeSynth&, ui::GuitarSynth& g) {
    g.armLearn(synth::Macro::DelayMix);
    g.onMidi(midi::Event::cc(0, 21, 3), ui::MidiSource::Usb);
    g.armLearn(synth::Macro::ReverbMix);
    g.onMidi(midi::Event::cc(4, 22, 3), ui::MidiSource::Din);
  });
  addSynth("synth_monitor", "fn+5", [](FakeSynth& b, ui::GuitarSynth& g) {
    b.strum();
    const uint8_t notes[] = {40, 47, 52, 56, 59, 64};
    for (int i = 0; i < 6; ++i) {
      g.onMidi(midi::Event::noteOn(static_cast<uint8_t>(i), notes[i], 90 + i),
               ui::MidiSource::Usb);
    }
    g.onMidi(midi::Event::bend(3, 2048), ui::MidiSource::Usb);
    g.onMidi(midi::Event::cc(0, 74, 64), ui::MidiSource::Din);
    g.onMidi({0xC0, 3, 0}, ui::MidiSource::Usb);
    g.onMidi(midi::Event::noteOff(0, 40), ui::MidiSource::Usb);
  });
  addSynth("synth_monitor_empty", "fn+5", nullptr);
  addSynth("synth_keys", "fn+6 a d g", nullptr);
  auto addSeq = [&](const char* name, const char* keys, std::function<void(ui::SeqMode&)> setUp) {
    add(name, Mode::Sequencer, keys);
    list.back().setUpSeq = std::move(setUp);
  };
  // A small song: a synth chord part, bass, hats and a sparse lead, playing.
  auto song = [](ui::SeqMode& m) {
    seq::Project& p = m.project();
    const uint8_t chords[4][3] = {{52, 59, 67}, {48, 55, 64}, {55, 62, 71}, {50, 57, 66}};
    for (int c = 0; c < 4; ++c) {
      for (uint8_t n : chords[c]) p.addNote(0, 0, static_cast<uint8_t>(c * 4), n);
    }
    for (int i = 0; i < 16; i += 2) p.addNote(0, 1, static_cast<uint8_t>(i), 36);
    p.tracks[1].profile = ui::kOutputMidi;
    for (int i = 0; i < 16; ++i) p.addNote(0, 2, static_cast<uint8_t>(i), 42);
    p.steps.find(0, 2, 3)->ratchet = 3;
    p.lengths[0][3] = 32;
    for (int i : {0, 3, 6, 10, 19, 22, 27}) p.addNote(0, 3, static_cast<uint8_t>(i), 72);
    p.tracks[4].muted = true;
    p.addNote(0, 4, 8, 60);
    p.steps.find(0, 0, 4)->velocity = 70;
    p.steps.find(0, 0, 8)->probability = 50;
    m.togglePlay();
    for (int i = 0; i < 5 * 24 + 3; ++i) m.sequencer().advanceMicros(5209);
  };
  addSeq("seq_patterns", "", song);
  addSeq("seq_patterns_empty", "", nullptr);
  addSeq("seq_patterns_queued_rec", "r right", song);
  addSeq("seq_steps", "fn+2 right right right right v", song);
  addSeq("seq_steps_empty", "fn+2 right", nullptr);
  addSeq("seq_steps_keys", "fn+2 e", [](ui::SeqMode& m) {
    m.project().addNote(0, 0, 0, 60);
    m.project().addNote(0, 0, 0, 64);
    m.setRecording(true);
  });
  addSeq("seq_steps_long_track", "4 enter down down down", song);
  addSeq("seq_track", "fn+3", song);
  addSeq("seq_track_scrolled", "fn+3 down down down down down down down down down down down",
         [](ui::SeqMode& m) {
           m.project().tracks[0].arp.mode = seq::ArpMode::UpDown;
           m.project().tracks[0].fx.scale = seq::Scale::Dorian;
           m.project().tracks[0].fx.echoRepeats = 2;
         });
  addSeq("seq_project", "fn+4", song);
  addSeq("seq_project_load", "fn+4 down down down down down down down down enter", [](ui::SeqMode& m) {
    m.saveSlot(1);
  });
  auto addLfo = [&](const char* name, const char* keys, std::function<void(ui::LfoMode&)> setUp) {
    add(name, Mode::Lfo, keys);
    list.back().setUpLfo = std::move(setUp);
  };
  // A rig of a few LFOs and envelopes on a synth with a profile, run for a while.
  auto rig = [](ui::LfoMode& l) {
    struct Setup {
      int slot;
      seq::ModSource source;
      uint8_t cc;
      seq::LfoShape shape;
      uint16_t period;
    };
    const Setup setups[] = {
        {0, seq::ModSource::Lfo, 43, seq::LfoShape::Sine, 384},
        {1, seq::ModSource::Lfo, 44, seq::LfoShape::Triangle, 192},
        {2, seq::ModSource::Envelope, 45, seq::LfoShape::Sine, 384},
        {3, seq::ModSource::Lfo, 74, seq::LfoShape::SmoothRandom, 96},
        {5, seq::ModSource::Lfo, 10, seq::LfoShape::Square, 768},
        {9, seq::ModSource::Lfo, 1, seq::LfoShape::Saw, 384},
    };
    for (const Setup& s : setups) {
      seq::CcMod& m = l.mod(s.slot);
      m.source = s.source;
      m.cc = s.cc;
      m.lfo.shape = s.shape;
      m.lfo.periodTicks = s.period;
      m.channel = 2;
      m.env.attackTicks = 24;
      m.env.decayTicks = 96;
      m.env.sustain = 40;
      m.env.releaseTicks = 192;
    }
    l.mod(1).low = 30;
    l.mod(1).high = 100;
    for (int s : {0, 1, 2, 3}) l.setProfile(s, 2);
    l.setInputChannel(0);
    for (int i = 0; i < 160; ++i) {
      if (i == 40) l.input(midi::Event::noteOn(0, 60, 100));
      if (i == 110) l.input(midi::Event::noteOff(0, 60));
      for (int t = 0; t < 8; ++t) l.sequencer().advanceMicros(5209);
      l.sample();
    }
  };
  // Slots on device charts from ../midi, as the board would load them from /sd/midi.
  auto devices = [rig](ui::LfoMode& l) {
    rig(l);
    auto load = [&](const char* device, int setup, int slot) {
      const int index = deviceIndex(device);
      const int profile = ui::profiles().profileForDevice(index);
      ui::DeviceMap* map = new ui::DeviceMap;
      ui::SetupFile* file = new ui::SetupFile;
      if (gDevices.readDevice(index, *map) && gDevices.readSetups(index, *map, *file)) {
        ui::applySetup(file->setups[setup], file->channel, l, slot, profile);
      }
      delete map;
      delete file;
    };
    load("Hologram Microcosm", 0, 0);
    load("Chase Bliss Onward", 1, 2);
    load("Fred's Lab Tooro", 0, 4);
    l.mod(6).source = seq::ModSource::Lfo;
    l.setProfile(6, ui::profiles().profileForDevice(deviceIndex("Chase Bliss Bad Mood")));
    l.setCc(6, 56);  // factory reset: blocked
    for (int i = 0; i < 120; ++i) {
      for (int t = 0; t < 8; ++t) l.sequencer().advanceMicros(5209);
      l.sample();
    }
  };
  auto onDevice = [](const char* device, uint8_t cc) {
    return [device, cc](ui::LfoMode& l) {
      l.mod(0).source = seq::ModSource::Lfo;
      l.setProfile(0, ui::profiles().profileForDevice(deviceIndex(device)));
      l.setCc(0, cc);
      for (int i = 0; i < 40; ++i) {
        for (int t = 0; t < 8; ++t) l.sequencer().advanceMicros(5209);
        l.sample();
      }
    };
  };
  addLfo("lfo_slots_devices", "", devices);
  addLfo("lfo_edit_device", "fn+2", onDevice("Hologram Microcosm", 20));
  addLfo("lfo_device_picker", "fn+2 down down enter", onDevice("Hologram Microcosm", 9));
  addLfo("lfo_cc_picker", "fn+2 down down down down enter", onDevice("Hologram Microcosm", 9));
  addLfo("lfo_cc_picker_deluge", "fn+2 down down down down enter",
         onDevice("Synthstrom Deluge", 74));
  addLfo("lfo_load_setup", "l", onDevice("Hologram Microcosm", 9));
  addLfo("lfo_load_setup_devices", "l", nullptr);
  addLfo("lfo_load_setup_confirm", "l enter", onDevice("Hologram Microcosm", 9));
  addLfo("lfo_slots", "", rig);
  addLfo("lfo_slots_empty", "", nullptr);
  addLfo("lfo_slots_page2", "right", rig);
  addLfo("lfo_edit_lfo", "fn+2", rig);
  addLfo("lfo_edit_env", "down down fn+2 down down down down down down down down", rig);
  addLfo("lfo_scope", "fn+3", rig);
  addLfo("lfo_scope_env", "down down fn+3", rig);
  addLfo("lfo_scope_off", "down down down down fn+3", rig);
  addLfo("lfo_clock", "fn+4", rig);
  add("system", Mode::GuitarSynth, "fn+7");
  add("system_volume", Mode::GuitarSynth, "fn+7 down inc inc binc", nullptr);
  // Scrolled down to the Battery row, charging and low.
  add("system_battery_charging", Mode::GuitarSynth,
      "fn+7 down down down down down down down down down down down", [](FakeSystem& f) {
        f.s.batteryState = ui::BatteryState::Charging;
        f.s.batteryPercent = 12;
        f.s.batteryMv = 3610;
      });
  add("system_battery_switched_off", Mode::GuitarSynth,
      "fn+7 down down down down down down down down down down down", [](FakeSystem& f) {
        f.s.batteryState = ui::BatteryState::SwitchedOff;
        f.s.batteryPercent = 100;
        f.s.batteryMv = 4620;
      });
  add("system_host_minichord", Mode::GuitarSynth, "fn+7",
      [](FakeSystem& f) { f.useHost(true, true); });
  add("system_host_not_midi", Mode::GuitarSynth, "fn+7",
      [](FakeSystem& f) { f.useHost(true, false); });
  add("system_host_none", Mode::Lfo, "tab", [](FakeSystem& f) {
    f.useHost(false, false);
    f.s.audioRunning = false;
  });
  add("system_scrolled", Mode::GuitarSynth, "fn+7 down down down down down");
  add("diagnostics", Mode::GuitarSynth, "fn+7 down down down down enter");
  add("diagnostics_no_audio", Mode::Lfo, "tab down down down down enter",
      [](FakeSystem& f) { f.s.audioRunning = false; });
  add("confirm_usb_role", Mode::GuitarSynth, "fn+7 enter");
  add("confirm_usb_role_yes", Mode::GuitarSynth, "fn+7 enter right");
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

  // One synth profile from SD, as the board would load it.
  static const char kProfile[] =
      "name = Minilogue XD\nchannel = 3\n43 = Cutoff\n44 = Resonance\n45 = EG amount\n"
      "74 = Drive\n";
  ui::Profile profile;
  ui::parseProfile(kProfile, static_cast<int>(sizeof(kProfile) - 1), profile);
  ui::profiles().add(profile);
  // And the device charts, after it.
  gDevices.scan("../midi");
  for (int i = 0; i < gDevices.deviceCount(); ++i) {
    ui::profiles().addDevice(gDevices.deviceName(i), i);
  }

  int failures = 0;
  for (const Scenario& scenario : scenarios()) {
    FakeSystem system;
    system.currentMode = scenario.mode;
    if (scenario.setUp) scenario.setUp(system);
    static ui::Canvas canvas;
    ui::App app(system);
    ModePages pages;
    pages.addTo(app, scenario.mode);
    if (scenario.setUpSynth) scenario.setUpSynth(pages.backend, pages.guitar);
    pages.guitar.begin();
    pages.seqMode.begin();
    if (scenario.setUpSeq) scenario.setUpSeq(pages.seqMode);
    pages.lfoMode.setDeviceStore(&gDevices);
    pages.lfoMode.begin();
    if (scenario.setUpLfo) scenario.setUpLfo(pages.lfoMode);
    ui::SplashScreen splash;
    uint32_t now = 1000;
    if (scenario.splash) {
      scenario.setUpSplash(splash);
      splash.setStart(now);
      app.showSplash(&splash);
      now += scenario.splashMs;
    }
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
