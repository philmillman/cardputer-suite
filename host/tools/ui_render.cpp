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

#include "cards/eightmu_screens.h"
#include "cards/net_screens.h"
#include "cards/screens.h"
#include "cards/splash.h"
#include "fake_cards.h"
#include "fake_eightmu.h"
#include "fake_seq.h"
#include "fake_synth.h"
#include "fake_system.h"
#include "key_script.h"
#include "png_writer.h"
#include "sistra_render.h"
#include "clack_screens.h"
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
  bool workshopSplash = false;  // Workshop Cardputer's splash rather than Bay Mud's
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
  ui::ModScreen mod{guitar};
  seq::Project project;
  FakeSeq seqBackend;
  seq::Sequencer sequencer{project, seqBackend};
  ui::SeqMode seqMode{project, sequencer, seqBackend};
  ui::PatternsScreen patterns{seqMode};
  ui::StepsScreen steps{seqMode};
  ui::TrackScreen track{seqMode};
  ui::MixerScreen mixer{seqMode};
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
  ui::LfoProjectScreen lfoProjectPage{lfoMode};
  ui::SystemScreen system;

  void addTo(ui::App& app, ui::Mode mode) {
    switch (mode) {
      case ui::Mode::Sequencer:
        app.addPage(&patterns);
        app.addPage(&steps);
        app.addPage(&track);
        app.addPage(&mixer);
        app.addPage(&projectPage);
        break;
      case ui::Mode::Lfo:
        app.addPage(&lfoSlots);
        app.addPage(&lfoEdit);
        app.addPage(&lfoScope);
        app.addPage(&lfoClock);
        app.addPage(&lfoProjectPage);
        break;
      default:
        app.addPage(&perform);
        app.addPage(&sound);
        app.addPage(&setup);
        app.addPage(&learn);
        app.addPage(&monitor);
        app.addPage(&keys);
        app.addPage(&mod);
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

  // Workshop Cardputer's, set up as firmware/main/cards does.
  auto addWorkshopSplash = [&](const char* name, uint32_t ms,
                               std::function<void(ui::SplashScreen&)> setUp) {
    addSplash(name, [setUp](ui::SplashScreen& s) {
      s.setStatus("Cards for the Workshop Computer");
      if (setUp) setUp(s);
    });
    list.back().workshopSplash = true;
    list.back().splashMs = ms;
  };
  addWorkshopSplash("cards_splash", 2000, nullptr);
  static char workshopFrameNames[33][32];
  for (int i = 0; i <= 32; ++i) {
    std::snprintf(workshopFrameNames[i], sizeof(workshopFrameNames[i]), "cards_splash_t%04d",
                  i * 50);
    addWorkshopSplash(workshopFrameNames[i], static_cast<uint32_t>(i * 50), nullptr);
  }
  addWorkshopSplash("cards_splash_errors", 2000, [](ui::SplashScreen& s) {
    s.addMessage("Restarted by crash, last stage: usb", ui::kBad);
    s.addMessage("No SD card", ui::kBad);
  });
  addWorkshopSplash("cards_splash_waiting", 2000,
                    [](ui::SplashScreen& s) { s.setWaitForKey(true); });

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
  // Tilt routed to the cutoff and an LFO to pitch, with the board tipped and shaken.
  const auto tilted = [](FakeSynth& b, ui::GuitarSynth& g) {
    b.motionNow.present = true;
    b.motionNow.tiltX = 0.42f;
    b.motionNow.tiltY = -0.1f;
    b.motionNow.shake = 0.6f;
    g.setModParam(synth::Param::Lfo1Shape, static_cast<float>(synth::LfoShape::Triangle));
    g.setModParam(synth::Param::Lfo1Rate, 4.0f);
    g.setModParam(synth::Param::Mod1Source, static_cast<float>(synth::ModSource::TiltX));
    g.setModParam(synth::Param::Mod1Amount, -0.5f);
    g.setModParam(synth::Param::Mod2Source, static_cast<float>(synth::ModSource::Lfo1));
    g.setModParam(synth::Param::Mod2Target, static_cast<float>(synth::ModTarget::Pitch));
    g.setModParam(synth::Param::Mod2Amount, 0.02f);
  };
  addSynth("synth_mod", "fn+7", tilted);
  addSynth("synth_mod_routes", "fn+7 down down down down down down down down down", tilted);
  addSynth("synth_mod_no_sensor", "fn+7", nullptr);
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
  addSeq("seq_track_mods", "fn+3 down down down down down down down down down down down down down down down down down down down down down down down down down enter down inc inc inc down down down down down down inc", song);
  addSeq("seq_track_scrolled", "fn+3 down down down down down down down down down down down",
         [](ui::SeqMode& m) {
           m.project().tracks[0].arp.mode = seq::ArpMode::UpDown;
           m.project().tracks[0].fx.scale = seq::Scale::Dorian;
           m.project().tracks[0].fx.echoRepeats = 2;
         });
  addSeq("seq_project", "fn+5", [song](ui::SeqMode& m) {
    song(m);
    m.setSwing(58);
  });
  addSeq("seq_project_load", "fn+5 down down down down down down down down down down enter", [](ui::SeqMode& m) {
    m.saveSlot(1);
  });
  addSeq("seq_project_sd", "fn+5 down down down down down down down down down down down down enter",
         [song](ui::SeqMode& m) {
           song(m);
           m.saveSd("Bay Mud demo");
           m.saveSd("night drive");
           m.saveSd("jam 2");
         });
  addSeq("seq_patterns_solo", "", [song](ui::SeqMode& m) {
    song(m);
    m.toggleSolo(0);
    m.toggleSolo(3);
    m.setSwing(62);
  });
  addSeq("seq_patterns_copy_confirm", "c", [song](ui::SeqMode& m) {
    song(m);
    m.project().addNote(1, 2, 0, 42);
  });
  addSeq("seq_project_copy_to", "fn+5 down down down down down down enter 9", song);
  addSeq("seq_mixer", "fn+4", [song](ui::SeqMode& m) {
    song(m);
    seq::Project& p = m.project();
    for (int t : {2, 3, 5}) p.tracks[t].profile = ui::kOutputSynth;
    p.tracks[2].synthLevel = 65;
    p.tracks[3].synthLevel = 80;
    p.tracks[5].synthLevel = 40;
    m.toggleSolo(3);
    m.applySynth();
  });
  addSeq("seq_mixer_midi_track", "fn+4 right", song);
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
  addLfo("lfo_edit_motion", "fn+2 down inc inc down down down down down down down", rig);
  addLfo("lfo_edit_env", "down down fn+2 down down down down down down down down down", rig);
  addLfo("lfo_slots_solo", "", [rig](ui::LfoMode& l) {
    rig(l);
    l.toggleSolo(1);
    l.toggleSolo(3);
  });
  addLfo("lfo_edit_bipolar", "fn+2 down down down down down down down", [rig](ui::LfoMode& l) {
    rig(l);
    l.mod(0).setBipolar(true);
    l.mod(0).low = 64;
    l.mod(0).depth = 24;
    for (int i = 0; i < 40; ++i) l.sequencer().advanceMicros(5209);
  });
  addLfo("lfo_scope", "fn+3", rig);
  addLfo("lfo_scope_env", "down down fn+3", rig);
  addLfo("lfo_scope_off", "down down down down fn+3", rig);
  addLfo("lfo_clock", "fn+4", rig);
  auto saved = [rig](ui::LfoMode& l) {
    rig(l);
    l.saveSd("ambient pedals");
    l.saveSd("Sledge swells");
    l.saveSd("live rig");
  };
  addLfo("lfo_project", "fn+5", saved);
  addLfo("lfo_project_sd", "fn+5 down enter", saved);
  add("system", Mode::GuitarSynth, "fn+8");
  add("manual", Mode::GuitarSynth, "fn+h");
  add("system_volume", Mode::GuitarSynth, "fn+8 down inc inc binc", nullptr);
  // Scrolled down to the Battery row, charging and low.
  add("system_battery_charging", Mode::GuitarSynth,
      "fn+8 down down down down down down down down down down down", [](FakeSystem& f) {
        f.s.batteryState = ui::BatteryState::Charging;
        f.s.batteryPercent = 12;
        f.s.batteryMv = 3610;
      });
  add("system_battery_switched_off", Mode::GuitarSynth,
      "fn+8 down down down down down down down down down down down", [](FakeSystem& f) {
        f.s.batteryState = ui::BatteryState::SwitchedOff;
        f.s.batteryPercent = 100;
        f.s.batteryMv = 4620;
      });
  add("system_host_minichord", Mode::GuitarSynth, "fn+8",
      [](FakeSystem& f) { f.useHost(true, true); });
  add("system_host_not_midi", Mode::GuitarSynth, "fn+8",
      [](FakeSystem& f) { f.useHost(true, false); });
  add("system_host_none", Mode::Lfo, "tab", [](FakeSystem& f) {
    f.useHost(false, false);
    f.s.audioRunning = false;
  });
  add("system_scrolled", Mode::GuitarSynth, "fn+8 down down down down down");
  add("diagnostics", Mode::GuitarSynth, "fn+8 down down down down enter");
  add("diagnostics_no_audio", Mode::Lfo, "tab down down down down enter",
      [](FakeSystem& f) { f.s.audioRunning = false; });
  add("confirm_usb_role", Mode::GuitarSynth, "fn+8 enter");
  add("confirm_usb_role_yes", Mode::GuitarSynth, "fn+8 enter right");
  add("mode_menu", Mode::Sequencer, "fn+`");
  add("mode_menu_confirm", Mode::GuitarSynth, "fn+` down enter");
  // With Workshop Cardputer in the board's other slot.
  add("mode_menu_two_firmwares", Mode::Sequencer, "fn+` down down",
      [](FakeSystem& f) { f.hasOther = true; });
  add("mode_menu_two_firmwares_confirm", Mode::GuitarSynth, "fn+` down down down enter",
      [](FakeSystem& f) { f.hasOther = true; });
  add("panic_toast", Mode::GuitarSynth, "fn+x");
  add("flasher_confirm", Mode::Sequencer, "fn+b");
  return list;
}

// ---- Workshop Cardputer ----

// The pages that firmware has. Mirrors what its main puts in the App.
struct CardsPages {
  FakeCards model;
  cards::WriteScreen write{model};
  cards::CardScreen card{model, write};
  cards::CardsScreen catalogue{model, card};
  cards::FilesScreen files{model, write};
  cards::ComputerScreen computer{model};
  FakeNet net;
  cards::NetworkScreen network{net};
  cards::SystemPage system;
  FakeEightMu eightMu;
  cards::EightMuScreen eightMuPage{eightMu};
};

struct CardsScenario {
  const char* name;
  const char* keys;
  std::function<void(FakeCards&, FakeSystem&)> setUp;
  // After the keys, before the frame: moves a job along or changes the link.
  std::function<void(FakeCards&)> after;
  // WiFi scenarios: the screens that fetch things are given the network, as the firmware
  // does, and this sets it up and moves its job along.
  bool wifi = false;
  std::function<void(FakeNet&)> netSetUp;
  std::function<void(FakeNet&)> netAfter;
  // Typed after the keys, a character at a time with Shift where it needs it.
  const char* typed = nullptr;
  std::function<void(FakeEightMu&)> eightMuSetUp;
};

// Makes the fake system look like the board in host mode with the cable's state.
void syncCardsSystem(const FakeCards& cards, FakeSystem& system) {
  const cards::LinkStatus link = cards.link();
  system.s.usbRole = ui::UsbRole::Host;
  system.s.usbMounted = false;
  system.s.hostAttached = link.link != cards::Link::None;
  system.s.hostMidi = link.link == cards::Link::BootRom;
  system.s.vid = link.vid;
  system.s.pid = link.pid;
}

void fillFiles(FakeCards& c) {
  c.addFile("Chord Blimey.uf2", 262144);
  c.addFile("Goldfish.uf2", 311296);
  c.addFile("Reverb+.uf2", 524288);
  c.addFile("Simple MIDI.uf2", 262144);
  c.addFile("Turing Machine.uf2", 1572864);
  c.addFile("Utility Pair - 2024 revision, with the long name.uf2", 4096000);
  c.addFile("Sample Slicer.uf2", 16777216);
}

// Invented cards, not the real catalogue: enough to scroll, and one of each kind of thing
// the screens treat differently.
void fillCatalogue(FakeCards& c) {
  const uint32_t k = 1024;
  c.addCard("Amber Drift", 'R', "1.0", "Test Maker",
            "A slow, drifting sample player for long ambient pieces.",
            "Plays a sample slowly, so it drifts.\nTurn the main knob to choose where.",
            {{"Amber Drift", 212 * k, true, false}});
  c.addCard("Arpeggio Garden", 'B', "0.9", "Fern Studio", "Grows arpeggios from a few notes.",
            "Hold a chord and the garden grows.", {{"Arpeggio Garden", 300 * k, false, false}});
  c.addCard("Basil Echo", 'R', "2.1", "Test Maker", "A tape echo, with a stereo version.",
            "Echo with wow and flutter.",
            {{"Basil Echo", 250 * k, true, false}, {"Basil Echo Stereo", 280 * k, true, false}});
  c.addCard("Brass Tacks", 'W', "-", "Test Maker", "Hammered metal sounds, still being tuned.", "",
            {{"Brass Tacks", 190 * k, false, false}});
  c.addCard("Cinder Clock", 'R', "1.2", "Ash Audio", "A clock divider with a glowing swing control.",
            "Divides and multiplies a clock.", {{"Cinder Clock", 120 * k, true, false}});
  c.addCard("Copper Loop", 'R', "1.0", "Ash Audio", "Loops what you play, round and round.",
            "A looper.", {{"Copper Loop", 400 * k, false, false}});
  c.addCard("Dust Choir", 'R', "0.3", "Fern Studio", "Choral pads from noise.", "Voices in dust.",
            {{"Dust Choir", 330 * k, true, false}}, true);
  c.addCard("Ember Pad", 'B', "0.5", "Ash Audio", "A warm pad with a huge sample bank.", "",
            {{"Ember Pad", 12u * 1024 * k, false, true}});
  c.addCard("Fern Sampler", 'R', "3.0", "Fern Studio", "Four voices of sample playback from flash.",
            "Big samples need the big card.", {{"Fern Sampler", 3900 * k, true, true}});
  c.addCard("Glass Bells", 'R', "1.0", "Test Maker", "Struck glass, tuned to the knob.",
            "Bells.", {});
  c.addCard("Harbour Fog", 'R', "1.1", "Test Maker", "Reverb.", "", {{"Harbour Fog", 260 * k, true, false}});
  c.addCard("Ivory Grains", 'R', "1.4", "Test Maker", "Granular piano.", "",
            {{"Ivory Grains", 500 * k, false, false}});
  c.addCard("Juniper Gate", 'R', "1.0", "Ash Audio", "A gate and trigger toolbox.", "",
            {{"Juniper Gate", 90 * k, true, false}});
  c.addCard("Kelp Sequencer", 'B', "0.7", "Fern Studio", "Eight steps that wave about.", "",
            {{"Kelp Sequencer", 140 * k, false, false}});
  c.addCard("Lantern Delay", 'R', "1.0", "Test Maker", "A delay that glows.", "",
            {{"Lantern Delay", 150 * k, true, false}});
  c.addCard("Moth Oscillator", 'R', "1.3", "Test Maker", "Wobbly oscillators.", "",
            {{"Moth Oscillator", 170 * k, true, false}});
  c.addCard("Nettle Filter", 'W', "-", "Ash Audio", "A prickly filter.", "",
            {{"Nettle Filter", 110 * k, false, false}});
  c.addCard("Orbit Slicer", 'R', "2.0", "Fern Studio", "Slices audio into orbiting pieces.",
            "Slice and rearrange.",
            {{"Orbit Slicer", 300 * k, true, false}, {"Orbit Slicer Lite", 200 * k, false, false}});
  c.addCard("Pebble Clock Divider", 'R', "1.0", "Test Maker", "Clocks.", "",
            {{"Pebble Clock Divider", 80 * k, false, false}});
  c.addCard("Quartz Verb", 'R', "1.0", "Ash Audio", "A bright reverb.", "",
            {{"Quartz Verb", 280 * k, true, false}});
  c.addCard("Rust Machine", 'R', "1.0", "Test Maker", "A drum machine.", "",
            {{"Rust Machine", 640 * k, false, false}});
  c.addCard("Static Weather", 'R', "1.0", "Test Maker", "Noise and crackle.", "",
            {{"Static Weather", 100 * k, true, false}});
  c.addCard("Tern Quantiser", 'R', "1.0", "Fern Studio", "Snaps notes to a scale.", "",
            {{"Tern Quantiser", 100 * k, false, false}});
  c.addCard("Umber Lines", 'B', "0.2", "Ash Audio", "A line drawing sequencer.", "",
            {{"Umber Lines", 130 * k, false, false}});
  c.addCard("Velvet Pulse", 'R', "1.0", "Test Maker", "Soft pulse waves.", "",
            {{"Velvet Pulse", 100 * k, true, false}});
  c.addCard("Willow Shaper", 'R', "1.0", "Test Maker", "A wave shaper.", "",
            {{"Willow Shaper", 100 * k, false, false}});
  static const char kSummary[] =
      "Wobbling Moon takes whatever comes in and breaks it into tiny grains, then plays them "
      "back in clusters that drift in and out of time.\n\n"
      "The main knob sets the size of the grains, from a fine dust to long smears. The X knob "
      "sets how many play at once, and Y picks how far each one is moved around.\n\n"
      "Switch Up holds the clouds still. Switch Middle follows the input. Switch Down freezes "
      "everything so you can play over it.\n\n"
      "Pulse in 1 starts a new cluster. Pulse out 1 fires as each cluster begins. CV in 1 and 2 "
      "move the grain size and the spread.\n\n"
      "This version has four builds: mono and stereo, each in a short and a long buffer. The "
      "long buffers use most of the flash, so they need the larger card. Start with the short "
      "mono one if you are not sure.\n\n"
      "Made for the Workshop System. Share what you make.";
  c.addCard("Wobbling Moon Grain Cluster", 'B', "2.4.1", "Somebody With A Rather Long Name",
            "Breaks sound into tiny grains and plays them back in drifting clusters. Mono and "
            "stereo builds, short and long buffers; the long ones need the bigger card to fit.",
            kSummary,
            {{"Wobbling Moon mono, short buffer", 300 * k, true, false},
             {"Wobbling Moon stereo, short buffer", 420 * k, true, false},
             {"Wobbling Moon mono, long buffer", 6u * 1024 * k, false, true},
             {"Wobbling Moon stereo, long buffer", 7u * 1024 * k, true, true}},
            true);
  c.addCard("Xylo Sprinkler", 'R', "1.0", "Test Maker", "Random xylophone.", "",
            {{"Xylo Sprinkler", 100 * k, true, false}});
  c.addCard("Yarrow Tape", 'R', "1.0", "Test Maker", "Tape saturation.", "",
            {{"Yarrow Tape", 100 * k, false, false}});
  c.addCard("Zinc Phaser", 'R', "1.0", "Ash Audio", "A phaser.", "",
            {{"Zinc Phaser", 100 * k, true, false}});
}

void fillEightMu(FakeEightMu& e) {
  cards::eightmu::Config c;
  c.major = 1;
  c.minor = 0;
  c.patch = 0;
  c.bankIndex = 7;
  for (int i = 0; i < cards::eightmu::kAnalogControls; ++i) {
    c.bank.usb[i] = {1, static_cast<uint8_t>(34 + i)};
    c.bank.trs[i] = {1, static_cast<uint8_t>(34 + i)};
  }
  for (int i = 0; i < cards::eightmu::kButtons; ++i) {
    c.bank.usbButtons[i] = {1, 0, static_cast<uint8_t>(36 + i), 100};
    c.bank.trsButtons[i] = {1, 0, static_cast<uint8_t>(36 + i), 100};
  }
  e.setConfig(c);
  for (int i = 0; i < cards::eightmu::kAnalogControls; ++i) {
    e.st.values[i] = static_cast<uint8_t>(i * 8);
    e.st.valuesSeen[i] = true;
  }
  e.st.buttonsPressed[0] = true;
}

cards::WriteResult failure(cards::WriteError error) {
  cards::WriteResult r;
  r.error = error;
  return r;
}

std::vector<CardsScenario> cardsScenarios() {
  std::vector<CardsScenario> list;
  const char* kAsk = "tab enter enter";
  auto add = [&](const char* name, const char* keys,
                 std::function<void(FakeCards&, FakeSystem&)> setUp,
                 std::function<void(FakeCards&)> after = nullptr) {
    list.push_back(
        {name, keys, std::move(setUp), std::move(after), false, nullptr, nullptr, nullptr,
         nullptr});
  };
  auto files = [](FakeCards& c, FakeSystem&) { fillFiles(c); };
  auto computer = [](cards::Link link) {
    return [link](FakeCards& c, FakeSystem&) {
      fillFiles(c);
      c.setLink(link, link == cards::Link::Other ? 0x16C0 : 0x2E8A,
                link == cards::Link::Other ? 0x0489 : 0x0003);
    };
  };
  const auto none = computer(cards::Link::None);
  const auto other = computer(cards::Link::Other);
  const auto boot = computer(cards::Link::BootRom);
  // Enter on the first file, then Yes in the dialog.
  const char* kStart = "tab enter enter right enter";
  auto fail = [&](const char* name, cards::WriteResult result) {
    add(name, kStart, boot, [result](FakeCards& c) { c.finish(result); });
  };

  auto eightMu = [](FakeCards&, FakeSystem&) {};
  auto add8mu = [&](const char* name, const char* keys, bool ready) {
    add(name, keys, eightMu);
    if (ready) list.back().eightMuSetUp = [](FakeEightMu& e) { fillEightMu(e); };
  };
  add8mu("cards_8mu_none", "tab tab tab tab tab", false);
  add8mu("cards_8mu", "tab tab tab tab tab", true);
  add8mu("cards_8mu_controls", "tab tab tab tab tab down enter", true);
  add8mu("cards_8mu_control", "tab tab tab tab tab down enter enter", true);
  add8mu("cards_8mu_buttons", "tab tab tab tab tab down down enter", true);
  add8mu("cards_8mu_button", "tab tab tab tab tab down down enter enter", true);
  add8mu("cards_8mu_options", "tab tab tab tab tab down down down enter", true);
  add8mu("cards_8mu_monitor", "tab tab tab tab tab down down down down down enter", true);

  auto catalogue = [](FakeCards& c, FakeSystem&) { fillCatalogue(c); };
  auto bootCatalogue = [](FakeCards& c, FakeSystem&) {
    fillCatalogue(c);
    c.setLink(cards::Link::BootRom, 0x2E8A, 0x0003);
  };
  const char* kLong = "w w enter";  // Wobbling Moon, the long one
  add("cards_list", "", catalogue);
  add("cards_manual", "fn+h", catalogue);
  add("cards_list_scrolled", "down down down down down down down down down down down down "
                              "down down",
      catalogue);
  add("cards_list_jump", "m", catalogue);
  add("cards_list_on_sd", "space", catalogue);
  add("cards_list_to_fetch", "space space", catalogue);
  // A few cards given stars.
  auto rated = [](FakeCards& c, FakeSystem&) {
    fillCatalogue(c);
    c.cardList[0].stars = 4;   // Amber Drift
    c.cardList[2].stars = 5;   // Basil Echo
    c.cardList[5].stars = 2;   // Copper Loop
    c.cardList[11].stars = 3;  // Ivory Grains
  };
  add("cards_list_stars", "", rated);
  add("cards_list_rated", "space space space", rated);
  add("cards_list_by_stars", "inc inc", rated);
  // Only cards with no firmware or all of it there: nothing left to fetch.
  add("cards_list_filter_empty", "space space", [](FakeCards& c, FakeSystem&) {
    c.addCard("Alpha Delay", 'R', "1.0", "Ann", "Echoes.", "", {{"Alpha Delay", 262144, true, false}});
    c.addCard("Empty", 'R', "1", "Ed", "None yet.", "", {});
  });
  add("cards_no_sd", "", [](FakeCards& c, FakeSystem&) { c.sd = false; });
  add("cards_missing", "", [](FakeCards&, FakeSystem&) {});
  add("cards_building", "", [](FakeCards& c, FakeSystem&) {
    c.catalogStatus.state = cards::CatalogState::Building;
    c.catalogStatus.done = 1800000;
    c.catalogStatus.total = 3000000;
  });
  add("cards_broken", "", [](FakeCards& c, FakeSystem&) {
    c.catalogStatus.state = cards::CatalogState::Broken;
  });
  add("cards_card", "enter", catalogue);
  add("cards_card_score", "enter down", rated);
  // A note on Amber Drift, as if written on a computer.
  auto noted = [](FakeCards& c, FakeSystem&) {
    fillCatalogue(c);
    c.cardList[0].stars = 4;
    c.notes[c.cardList[0].detail.id] =
        "Lovely with a slow LFO into CV 1.\n\nSet Drift to noon first, or it wanders off "
        "before the loop is long enough to hear.\n\nTry: Hold up, then record a chord.";
  };
  add("cards_card_notes_row", "enter down down", noted);
  add("cards_notes", "enter down down enter", noted);
  add("cards_notes_edit", "enter down down enter enter fn+; fn+; fn+; fn+;", noted);
  add("cards_notes_new", "c c enter down down enter", noted);
  add("cards_notes_save", "enter down down enter enter ! back", noted);
  add("cards_card_two_firmwares", "b enter", catalogue);
  add("cards_card_16mb", "f enter", catalogue);
  add("cards_card_no_firmware", "g enter", catalogue);
  add("cards_card_not_on_sd", "c c enter", catalogue);
  add("cards_card_long", kLong, catalogue);
  add("cards_card_unreadable", "enter", [](FakeCards& c, FakeSystem&) {
    fillCatalogue(c);
    c.detailFails = true;
  });
  add("cards_about", "w w enter down down down down down down enter", catalogue);
  add("cards_about_scrolled", "w w enter down down down down down down enter down down down "
                              "down down down down down",
      catalogue);
  add("cards_write_insert_16mb", "f enter enter", bootCatalogue);
  // A panel on Amber Drift, with a view for each switch position, and a README for Glass
  // Bells, whose panel says nothing.
  auto panels = [](FakeCards& c, FakeSystem&) {
    fillCatalogue(c);
    c.setPanel(0,
               "K\t-\tc\tmain\t\tDrift\tHow far the playback wanders from where it started\n"
               "K\t-\tc\tx\t\tSpeed\tPlayback speed, from a quarter to four times\n"
               "K\t-\tc\ty\t\tBlur\t\n"
               "K\t-\tc\tz\t\tHold\tMiddle: play\n"
               "K\t-\ti\taudio_l\taudio\tIn\tWhat's recorded\n"
               "K\t-\ti\tcv_1\tcv\tDrift CV\tAdds to Main\n"
               "K\t-\ti\tpulse_1\tpulse\tRecord\tA pulse starts recording\n"
               "K\t-\to\taudio_out_l\taudio\tOut\t\n"
               "K\t-\to\tcv_out_1\taudio\tWobble\tThe drift as a voltage\n"
               "K\t-\tl\tLED0\t\tRecording\tLit while recording\n"
               "S\tup\tFreeze the loop\n"
               "S\tmiddle\tPlay\n"
               "S\tdown\tRecord while held\n"
               "V\t0\tup\tUp\nV\t1\tmiddle\tMiddle\nV\t2\tdown\tDown\nW\tmiddle\n"
               "K\t0\tc\tz\t\tHold\tUp: the loop is frozen\n"
               "K\t2\tc\tz\t\tRecord\tDown: records while held\n"
               "K\t2\tc\tx\t\tLength\tHow long a recording is\n");
    c.setReadme(9,
                "# Glass Bells\n\nStruck glass, **tuned** to the knob. See [the "
                "video](https://youtu.be/x).\n\n![The panel](panel.png)\n\n## Controls\n\n"
                "| Control | What it does |\n|---|---|\n| Main | Pitch |\n| X | Decay |\n"
                "| Pulse In 1 | Strikes a bell |\n\n## Building\n\n```\nmake\n```\n");
  };
  add("cards_card_panel_row", "enter down down down", panels);
  add("cards_panel", "enter down down down enter", panels);
  add("cards_panel_scrolled", "enter down down down enter down down down down down down down "
                              "down down down down down",
      panels);
  add("cards_panel_down", "enter down down down enter space", panels);
  add("cards_readme", "g enter down down enter", panels);
  add("cards_readme_missing", "g enter down down enter", [](FakeCards& c, FakeSystem&) {
    fillCatalogue(c);
    c.setReadme(9, "", false);
  });

  add("cards_files", "tab down down", files);
  add("cards_files_empty", "tab", [](FakeCards&, FakeSystem&) {});
  add("cards_files_no_sd", "tab", [](FakeCards& c, FakeSystem&) { c.sd = false; });
  add("cards_files_many", "tab down down down down down down down down down down down down down",
      [](FakeCards& c, FakeSystem&) {
        for (int i = 0; i < 40; ++i) {
          char name[32];
          std::snprintf(name, sizeof(name), "Card number %02d.uf2", i);
          c.addFile(name, 262144u + static_cast<uint32_t>(i) * 40960u);
        }
      });
  add("cards_files_looked_again", "tab r", files);
  add("cards_write_connect", "tab enter", none);
  add("cards_write_other_device", "tab enter", other);
  add("cards_write_insert", "tab enter", boot);
  add("cards_write_ask", kAsk, boot);
  add("cards_write_checking", kStart, boot, [](FakeCards& c) {
    c.progress(cards::WritePhase::Checking, 100, 1000);
  });
  add("cards_write_writing", kStart, boot, [](FakeCards& c) {
    c.progress(cards::WritePhase::Writing, 40, 100);
  });
  add("cards_write_verifying", kStart, boot, [](FakeCards& c) {
    c.progress(cards::WritePhase::Verifying, 80, 100);
  });
  add("cards_write_restarting", kStart, boot, [](FakeCards& c) {
    c.progress(cards::WritePhase::Restarting, 0, 0);
  });
  add("cards_write_done", kStart, boot, [](FakeCards& c) { c.finish({}); });
  fail("cards_write_failed_nocard", failure(cards::WriteError::NoCard));
  {
    cards::WriteResult r = failure(cards::WriteError::TooSmall);
    r.cardBytes = 2u << 20;
    fail("cards_write_failed_small", r);
  }
  {
    cards::WriteResult r = failure(cards::WriteError::Link);
    r.deviceStatus = 99;
    r.address = 0x1000A000;
    fail("cards_write_failed_link", r);
  }
  {
    cards::WriteResult r = failure(cards::WriteError::File);
    r.fileError = cards::Uf2Error::Family;
    fail("cards_write_failed_file", r);
  }
  {
    cards::WriteResult r = failure(cards::WriteError::Mismatch);
    r.address = 0x1000A011;
    fail("cards_write_failed_mismatch", r);
  }
  add("cards_computer_none", "tab tab", none);
  add("cards_computer_other", "tab tab", other);
  add("cards_computer_ready", "tab tab", boot);
  add("cards_computer_restart_ask", "tab tab down down enter", boot);
  {
    const char* kSlot = "tab tab down enter";
    using cards::SlotState;
    auto slot = [&](const char* name, SlotState state, const char* title, const char* fw,
                    int sharing) {
      add(name, kSlot, boot, [=](FakeCards& c) { c.setSlot(state, title, fw, sharing); });
    };
    add("cards_slot_reading", kSlot, boot);
    slot("cards_slot_known", SlotState::Known, "Chord Blimey", "chord_blimey_v1.2", 0);
    slot("cards_slot_known_shared", SlotState::Known, "Wobbling Moon Sequencer Deluxe",
         "wobbling_moon_v0.9", 3);
    slot("cards_slot_unlisted", SlotState::Unlisted, "", "", 0);
    slot("cards_slot_blank", SlotState::Blank, "", "", 0);
    slot("cards_slot_no_list", SlotState::NoList, "", "", 0);
    slot("cards_slot_failed", SlotState::Failed, "", "", 0);
  }
  add("cards_help", "tab tab enter", none);
  add("cards_system", "tab tab tab tab", [](FakeCards& c, FakeSystem& f) {
    fillFiles(c);
    f.s.largestFreeBlock = 96 * 1024;
    f.s.freeHeap = 212 * 1024;
    f.s.minFreeHeap = 180 * 1024;
  });
  // With Bay Mud in the board's other slot.
  auto twoFirmwares = [](FakeCards& c, FakeSystem& f) {
    fillFiles(c);
    f.s.largestFreeBlock = 96 * 1024;
    f.s.freeHeap = 212 * 1024;
    f.s.minFreeHeap = 180 * 1024;
    f.hasOther = true;
    f.other = {"Bay Mud", "Guitar Synth, Sequencer, LFO"};
  };
  add("cards_system_two_firmwares", "tab tab tab tab down down", twoFirmwares);
  add("cards_back_to_bay_mud", "fn+`", twoFirmwares);
  // ---- WiFi ----
  using NetSetUp = std::function<void(FakeNet&)>;
  auto addNet = [&](const char* name, const char* keys, NetSetUp setUp, NetSetUp after = nullptr,
                    const char* typed = nullptr,
                    std::function<void(FakeCards&, FakeSystem&)> cardsSetUp = nullptr) {
    CardsScenario scenario{name, keys, cardsSetUp ? cardsSetUp : [](FakeCards&, FakeSystem&) {},
                           nullptr, true, std::move(setUp), std::move(after), typed, nullptr};
    list.push_back(std::move(scenario));
  };
  using cards::NetError;
  const char* kNetwork = "tab tab tab";
  // The networks in range, some of them invented. The saved one is second.
  auto inRange = [](FakeNet& n) {
    n.instantScan = true;
    n.addNetwork("Orchard Lane", -48);
    n.addNetwork("Studio WiFi", -55);
    n.addNetwork("Cafe Guest", -63, true);
    n.addNetwork("Upstairs neighbour's router", -67);
    n.addNetwork("BT-7K2P9X", -71);
    n.addNetwork("Hotspot 5G", -78);
    n.addNetwork("Printer-Direct", -86);
    n.setSaved("Studio WiFi");
  };
  // As above, with the saved one first, so Enter joins it without a password.
  auto savedFirst = [](FakeNet& n) {
    n.instantScan = true;
    n.addNetwork("Studio WiFi", -55);
    n.addNetwork("Orchard Lane", -48);
    n.setSaved("Studio WiFi");
  };
  addNet("cards_net_off", kNetwork, [](FakeNet& n) { n.setSaved("Studio WiFi"); });
  addNet("cards_net_on", kNetwork, [](FakeNet& n) {
    n.setSaved("Studio WiFi");
    n.setOn();
  });
  addNet("cards_net_joined", kNetwork, [](FakeNet& n) {
    n.setSaved("Studio WiFi");
    n.setJoined("Studio WiFi", -55);
  });
  addNet("cards_net_networks_scanning", "tab tab tab enter", inRange);
  addNet("cards_net_networks", "tab tab tab enter down", inRange);
  addNet("cards_net_networks_none", "tab tab tab enter",
         [](FakeNet& n) { n.instantScan = true; });
  addNet("cards_net_networks_failed", "tab tab tab enter", [](FakeNet& n) {
    n.instantScan = true;
    n.scanError = NetError::NoMemory;
  });
  addNet("cards_net_password", "tab tab tab enter enter", inRange, nullptr,
         "Tr1cky-P@ss_w0rd!x?#");
  addNet("cards_net_joining", "tab tab tab enter enter", savedFirst);
  addNet("cards_net_joined_done", "tab tab tab enter enter", savedFirst, [](FakeNet& n) {
    n.setJoined("Studio WiFi", -55);
    n.finish();
  });
  addNet("cards_net_join_wrong_password", "tab tab tab enter enter", savedFirst,
         [](FakeNet& n) { n.finish(NetError::WrongPassword); });
  addNet("cards_net_join_not_found", "tab tab tab enter enter", savedFirst,
         [](FakeNet& n) { n.finish(NetError::NotFound); });
  const char* kUpdate = "tab tab tab down enter";
  const uint32_t kCatalogue = 3355443;  // 3.2M
  addNet("cards_net_updating", kUpdate, [](FakeNet&) {},
         [=](FakeNet& n) { n.progress(kCatalogue * 4 / 10, kCatalogue); });
  addNet("cards_net_updated", kUpdate, [](FakeNet&) {}, [](FakeNet& n) { n.finish(); });
  addNet("cards_net_up_to_date", kUpdate, [](FakeNet&) {},
         [](FakeNet& n) { n.finish(NetError::None, 0, true); });
  addNet("cards_net_update_no_network", kUpdate, [](FakeNet&) {},
         [](FakeNet& n) { n.finish(NetError::NoNetwork); });
  addNet("cards_net_update_connection", kUpdate, [](FakeNet&) {},
         [](FakeNet& n) { n.finish(NetError::Connection); });
  // Enter on Copper Loop's firmware, which isn't on the SD card, and Yes.
  const char* kFetch = "c c enter enter right enter";
  auto copper = [](FakeNet& n) { n.downloadName = "Copper Loop"; };
  addNet("cards_net_fetching", kFetch, copper,
         [](FakeNet& n) { n.progress(240 * 1024, 400 * 1024); }, nullptr, catalogue);
  addNet("cards_net_fetched", kFetch, copper, [](FakeNet& n) { n.finish(); }, nullptr, catalogue);
  addNet("cards_net_fetch_damaged", kFetch, copper,
         [](FakeNet& n) { n.finish(NetError::Damaged); }, nullptr, catalogue);
  addNet("cards_net_fetch_sd", kFetch, copper, [](FakeNet& n) { n.finish(NetError::SdCard); },
         nullptr, catalogue);
  addNet("cards_net_fetch_server", kFetch, copper,
         [](FakeNet& n) { n.finish(NetError::Server, 404); }, nullptr, catalogue);
  addNet("cards_card_fetch_ask", "c c enter enter", copper, nullptr, nullptr, catalogue);
  addNet("cards_missing_with_wifi", "", [](FakeNet&) {});
  // Glass Bells' README isn't on the SD card yet.
  auto noReadme = [](FakeCards& c, FakeSystem&) {
    fillCatalogue(c);
    c.setReadme(9, "", false);
  };
  addNet("cards_readme_missing_wifi", "g enter enter", [](FakeNet&) {}, nullptr, nullptr,
         noReadme);
  addNet("cards_readme_fetch_ask", "g enter enter enter", [](FakeNet&) {}, nullptr, nullptr,
         noReadme);
  addNet("cards_readme_fetching", "g enter enter enter right enter",
         [](FakeNet& n) { n.downloadName = "Glass Bells"; }, nullptr, nullptr, noReadme);
  return list;
}

int renderCards(const std::string& outDir, int scale) {
  int failures = 0;
  for (const CardsScenario& scenario : cardsScenarios()) {
    FakeSystem system;
    system.s.audioRunning = false;
    system.s.largestFreeBlock = 96 * 1024;
    system.s.freeHeap = 212 * 1024;
    system.s.minFreeHeap = 180 * 1024;
    static ui::Canvas canvas;
    CardsPages pages;
    if (scenario.setUp) scenario.setUp(pages.model, system);
    if (scenario.wifi) {
      pages.card.setNet(&pages.net, &pages.network.jobScreen());
      pages.catalogue.setNet(&pages.net);
    }
    if (scenario.netSetUp) scenario.netSetUp(pages.net);
    if (scenario.eightMuSetUp) scenario.eightMuSetUp(pages.eightMu);
    syncCardsSystem(pages.model, system);
    ui::App app(system, {cards::kBadge, false, false, ui::Manual::Workshop});
    app.addPage(&pages.catalogue);
    app.addPage(&pages.files);
    app.addPage(&pages.computer);
    app.addPage(&pages.network);
    app.addPage(&pages.system);
    app.addPage(&pages.eightMuPage);
    uint32_t now = 1000;
    app.tick(now);
    for (const ui::RawKey& key : parseKeys(scenario.keys)) {
      app.handleKey(key);
      now += 50;
      app.tick(now);
    }
    if (scenario.typed) {
      for (const ui::RawKey& key : typedKeys(scenario.typed)) {
        app.handleKey(key);
        now += 50;
        app.tick(now);
      }
    }
    if (scenario.after) scenario.after(pages.model);
    if (scenario.netAfter) scenario.netAfter(pages.net);
    syncCardsSystem(pages.model, system);
    for (int i = 0; i < 3; ++i) {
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
  return failures;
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
    ui::BayMudSplash bayMudSplash;
    cards::WorkshopSplash workshopSplash;
    ui::SplashScreen& splash = scenario.workshopSplash
                                   ? static_cast<ui::SplashScreen&>(workshopSplash)
                                   : static_cast<ui::SplashScreen&>(bayMudSplash);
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
  failures += renderCards(outDir, scale);
  const auto saveShot = [scale](const ui::Canvas& canvas, const std::string& path) {
    const bool ok = save(canvas, path, scale);
    if (ok) {
      std::printf("%s\n", path.c_str());
    } else {
      std::fprintf(stderr, "couldn't write %s\n", path.c_str());
    }
    return ok;
  };
  failures += sistra_render::renderAll(outDir, saveShot);
  failures += clack_screens::renderAll(outDir, saveShot);
  return failures ? 1 : 0;
}
