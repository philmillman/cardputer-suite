#include <cmath>
#include <cstring>
#include <memory>
#include <string>

#include "../tools/fake_seq.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "seq/project.h"
#include "seq/sequencer.h"
#include "test.h"
#include "../tools/fake_synth.h"
#include "synth/macros.h"
#include "synth/params.h"
#include "ui/app.h"
#include "ui/guitar_synth.h"
#include "ui/seq_mode.h"
#include "ui/seq_screens.h"

using namespace ui;

namespace {

// A Project is 27KB, so the rig is static and reset for each test.
struct Rig {
  seq::Project project;
  FakeSeq fake;
  seq::Sequencer sequencer{project, fake};
  SeqMode mode{project, sequencer, fake};
  FakeSystem system;
  App app{system};
  PatternsScreen patterns{mode};
  StepsScreen steps{mode};
  TrackScreen track{mode};
  MixerScreen mixer{mode};
  ProjectScreen projectPage{mode};
  uint32_t now = 1000;

  Rig() {
    app.addPage(&patterns);
    app.addPage(&steps);
    app.addPage(&track);
    app.addPage(&mixer);
    app.addPage(&projectPage);
    mode.begin();
    app.tick(now);
  }
  void keys(const char* script) {
    for (const RawKey& k : parseKeys(script)) {
      app.handleKey(k);
      now += 50;
      app.tick(now);
    }
  }
  void key(char c, bool pressed) {
    RawKey k;
    k.key = c;
    k.pressed = pressed;
    app.handleKey(k);
  }
  bool sent(const midi::Event& e) const {
    for (const midi::Event& s : fake.sent) {
      if (s == e) return true;
    }
    return false;
  }
};

Rig* fresh() {
  static Rig* rig = nullptr;
  delete rig;
  rig = new Rig();
  return rig;
}

}  // namespace

TEST(seq_ui_new_project_defaults) {
  Rig& r = *fresh();
  CHECK_EQ(r.project.tracks[0].profile, kOutputSynth);
  CHECK_EQ(r.project.tracks[1].profile, kOutputMidi);
  CHECK_EQ(r.fake.preset, 0);
  CHECK(r.mode.channelInternal(0));
  CHECK(!r.mode.channelInternal(1));
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_begin_loads_working_copy) {
  Rig& r = *fresh();
  r.project.bpmHundredths = 9000;
  r.mode.toggleStep(3);
  CHECK(r.mode.saveSlot(0));
  r.project.reset();
  r.mode.begin();
  CHECK_EQ(r.project.bpmHundredths, 9000);
  CHECK(r.mode.step(3) != nullptr);
}

TEST(seq_ui_toggle_step_uses_entry_note) {
  Rig& r = *fresh();
  r.mode.toggleStep(2);
  CHECK(r.mode.step(2) != nullptr);
  CHECK_EQ(r.mode.step(2)->notes[0], 60);
  r.mode.changeStep(2, StepParam::Note, 7);
  CHECK_EQ(r.mode.step(2)->notes[0], 67);
  r.mode.toggleStep(5);  // the entry note follows the last edit
  CHECK_EQ(r.mode.step(5)->notes[0], 67);
  r.mode.toggleStep(2);
  CHECK(r.mode.step(2) == nullptr);
  CHECK(r.mode.takeDirty());
  CHECK(!r.mode.takeDirty());
}

TEST(seq_ui_step_params_clamp) {
  Rig& r = *fresh();
  r.mode.toggleStep(0);
  r.mode.changeStep(0, StepParam::Gate, 100);
  CHECK_EQ(r.mode.step(0)->gate, 200);
  r.mode.changeStep(0, StepParam::Probability, -100);
  CHECK_EQ(r.mode.step(0)->probability, 0);
  r.mode.changeStep(0, StepParam::Ratchet, 20);
  CHECK_EQ(r.mode.step(0)->ratchet, 8);
  r.mode.changeStep(0, StepParam::Note, 100);  // would go past 127: no change
  CHECK_EQ(r.mode.step(0)->notes[0], 60);
}

TEST(seq_ui_save_writes_without_lock) {
  Rig& r = *fresh();
  r.mode.toggleStep(1);
  CHECK(r.mode.saveSlot(4));
  CHECK_EQ(r.fake.lockedWrites, 0);
  CHECK(r.fake.fileSize(4) > 0);
  r.mode.toggleStep(1);
  r.mode.toggleStep(9);
  CHECK(r.mode.loadSlot(4));
  CHECK(r.mode.step(1) != nullptr);
  CHECK(r.mode.step(9) == nullptr);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_bad_slot_leaves_project) {
  Rig& r = *fresh();
  r.mode.toggleStep(6);
  r.fake.files[2] = {1, 2, 3, 4, 5, 6, 7, 8};
  CHECK(!r.mode.loadSlot(2));
  CHECK(!r.mode.loadSlot(7));  // empty
  CHECK(r.mode.step(6) != nullptr);
}

TEST(seq_ui_recording_writes_steps) {
  Rig& r = *fresh();
  r.mode.setRecording(true);
  r.mode.togglePlay();
  // 4 steps of 24 ticks in, at 120 BPM a tick is 5208us.
  for (int i = 0; i < 4 * 24; ++i) r.sequencer.advanceMicros(5209);
  r.mode.liveInput(midi::Event::noteOn(0, 64, 99));
  for (int i = 0; i < 12; ++i) r.sequencer.advanceMicros(5209);
  r.mode.liveInput(midi::Event::noteOff(0, 64));
  const seq::Step* s = r.mode.step(4);
  CHECK(s != nullptr);
  if (s) {
    CHECK_EQ(s->notes[0], 64);
    CHECK_EQ(s->velocity, 99);
    CHECK(s->gate >= 45 && s->gate <= 55);
  }
  CHECK(r.sent(midi::Event::noteOn(0, 64, 99)));  // and it played
}

TEST(seq_ui_not_recording_only_plays) {
  Rig& r = *fresh();
  r.mode.togglePlay();
  r.mode.liveInput(midi::Event::noteOn(0, 64, 99));
  CHECK(r.project.steps.size() == 0);
  CHECK(r.sent(midi::Event::noteOn(0, 64, 99)));
}

TEST(seq_ui_patterns_page_keys) {
  Rig& r = *fresh();
  r.keys("space");
  CHECK(r.sequencer.playing());
  r.keys("space 3 m");
  CHECK(!r.sequencer.playing());
  CHECK_EQ(r.mode.track(), 2);
  CHECK(r.project.tracks[2].muted);
  r.keys("right right");  // stopped, so the pattern changes at once
  CHECK_EQ(r.mode.pattern(), 2);
  r.keys("inc binc");
  CHECK_EQ(r.project.bpmHundredths, 12000 + 100 + 1000);
  r.keys("down enter");
  CHECK_EQ(r.app.page(), 1);
  CHECK_EQ(r.mode.track(), 3);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_steps_page_grid_and_params) {
  Rig& r = *fresh();
  r.keys("fn+2 right right enter v inc inc");
  CHECK_EQ(r.app.page(), 1);
  CHECK(r.mode.step(2) != nullptr);
  CHECK_EQ(r.mode.step(2)->velocity, 102);
  r.keys("down enter g bdec");
  CHECK(r.mode.step(10) != nullptr);
  CHECK_EQ(r.mode.step(10)->gate, 50);
  r.key(kKeyDelete, true);
  CHECK(r.mode.step(10) == nullptr);
  r.keys("left left left");  // wraps round the 16 steps
  CHECK_EQ(r.steps.cursor(), 7);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_steps_key_entry_builds_chord) {
  Rig& r = *fresh();
  r.keys("fn+2 e");
  CHECK(r.steps.keyEntry());
  r.key('a', true);
  r.key('a', false);
  r.key('d', true);
  r.key('d', false);
  CHECK(r.mode.step(0) != nullptr);
  CHECK_EQ(r.mode.step(0)->count, 2);
  CHECK(r.sent(midi::Event::noteOn(0, 60, 100)));  // auditioned on the track
  r.keys("enter");  // next step
  CHECK_EQ(r.steps.cursor(), 1);
  r.key(';', true);  // a note, not Up
  r.key(';', false);
  CHECK_EQ(r.mode.step(1)->notes[0], 76);
  r.keys("back");
  CHECK(!r.steps.keyEntry());
}

TEST(seq_ui_leaving_steps_releases_keys) {
  Rig& r = *fresh();
  r.keys("fn+2 e");
  r.mode.togglePlay();  // playing: keys play along
  r.key('a', true);
  r.keys("tab");
  CHECK(r.sent(midi::Event::noteOff(0, 60)));
}

TEST(seq_ui_track_page_changes_output) {
  Rig& r = *fresh();
  r.keys("fn+3 down inc");  // Output: Synth -> MIDI out
  CHECK_EQ(r.project.tracks[0].profile, kOutputMidi);
  CHECK(!r.mode.channelInternal(0));
  r.keys("down down down down down inc inc");  // Length
  CHECK_EQ(r.project.lengths[0][0], 18);
  r.keys("up up up up up up right");  // Track 2
  CHECK_EQ(r.mode.track(), 1);
}

TEST(seq_ui_new_project_sends_track_one_sound) {
  Rig& r = *fresh();
  CHECK_EQ(r.fake.synth.parts[0].preset, 0);
  for (int ch = 1; ch < 16; ++ch) CHECK_EQ(r.fake.synth.parts[ch].preset, -1);
}

TEST(seq_ui_track_page_synth_sound) {
  Rig& r = *fresh();
  r.keys("fn+3 down down down inc");  // Sound
  CHECK_EQ(r.project.tracks[0].synthPreset, 1);
  CHECK_EQ(r.fake.synth.parts[0].preset, 1);
  r.keys("down dec dec");  // Voices
  CHECK_EQ(r.project.tracks[0].synthVoices, 4);
  CHECK_EQ(r.fake.synth.parts[0].voices, 4);
  r.keys("down dec");  // Level
  CHECK_EQ(r.project.tracks[0].synthLevel, 95);
  CHECK_EQ(r.fake.synth.parts[0].level, 95);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_second_synth_track_gets_its_own_channel) {
  Rig& r = *fresh();
  r.project.tracks[1].channel = 0;  // as an older project might have it
  r.project.tracks[1].synthPreset = 5;
  r.keys("fn+3 right down inc");  // Track 2, Output: MIDI out -> Synth
  CHECK(r.mode.project().tracks[1].profile == kOutputSynth);
  CHECK_EQ(r.project.tracks[1].channel, 1);
  CHECK_EQ(r.fake.synth.parts[0].preset, 0);
  CHECK_EQ(r.fake.synth.parts[1].preset, 5);
  CHECK_EQ(r.mode.synthSoundTrack(1), 1);

  // Put back on track 1's channel, it plays track 1's sound.
  r.keys("down dec");
  CHECK_EQ(r.project.tracks[1].channel, 0);
  CHECK_EQ(r.mode.synthSoundTrack(1), 0);
  CHECK_EQ(r.fake.synth.parts[0].preset, 0);
  CHECK_EQ(r.fake.synth.parts[1].preset, -1);
}

TEST(seq_ui_project_page_clear_and_save) {
  Rig& r = *fresh();
  r.mode.toggleStep(0);
  r.keys("fn+5 down down down down down down down enter y");
  CHECK(r.mode.step(0) == nullptr);
  r.mode.toggleStep(4);
  r.keys("down down enter");  // Save to slot 1, which is empty: no confirm
  CHECK(r.fake.fileSize(1) > 0);
  r.keys("enter");  // now it asks first
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("back");
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_project_page_saves_and_opens_on_the_sd_card) {
  Rig& r = *fresh();
  r.mode.toggleStep(3);
  r.mode.setBpm(9700);
  // Save to SD card, typing a name with characters a file can't have.
  r.keys("fn+5 down down down down down down down down down down down enter j a m ? 1 enter");
  CHECK_EQ(r.fake.sdFiles.count("jam1"), 1u);
  CHECK(std::strcmp(r.mode.sdName(), "jam1") == 0);
  CHECK_EQ(r.fake.lockedWrites, 0);

  // A second name that's already on the card asks first.
  r.fake.sdFiles["other"] = r.fake.sdFiles["jam1"];
  r.mode.toggleStep(5);
  r.keys("enter");  // the name box opens with "jam1"
  r.keys("del del del del o t h e r enter");
  CHECK_EQ(r.app.stackDepth(), 1);  // the confirm
  r.keys("y");
  CHECK(r.fake.sdFiles["other"].size() > r.fake.sdFiles["jam1"].size());

  // Open from SD card, after a new project: the list is in name order.
  r.keys("down down enter y");  // New project
  CHECK(r.mode.step(3) == nullptr);
  r.keys("up enter");  // Open from SD card
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("enter y");  // jam1, the first
  CHECK(r.mode.step(3) != nullptr);
  CHECK(r.mode.step(5) == nullptr);
  CHECK_EQ(r.project.bpmHundredths, 9700u);
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_project_page_sd_without_a_card) {
  Rig& r = *fresh();
  r.fake.sdCard = false;
  r.mode.toggleStep(2);
  CHECK(!r.mode.saveSd("jam"));
  CHECK(!r.mode.loadSd("jam"));
  r.keys("fn+5 down down down down down down down down down down down down enter");  // Open
  CHECK_EQ(r.app.stackDepth(), 1);  // the list, saying there's no card
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(r.mode.step(2) != nullptr);
}

TEST(seq_ui_project_names_are_cleaned) {
  char out[kSdNameLength + 1];
  CHECK_EQ(cleanProjectName("  my song: take 2/3  ", out, sizeof(out)), 15);
  CHECK(std::strcmp(out, "my song take 23") == 0);
  CHECK_EQ(cleanProjectName("???", out, sizeof(out)), 0);
  CHECK_EQ(cleanProjectName("abcdefghijklmnopqrstuvwxyz0123", out, sizeof(out)), kSdNameLength);
}

TEST(seq_ui_project_page_synth_preset) {
  Rig& r = *fresh();
  r.keys("fn+5 down down down right right");  // Synth FX
  CHECK_EQ(r.project.internalPreset, 2);
  CHECK_EQ(r.fake.preset, 2);
  // The track's own sound doesn't change with the effects.
  CHECK_EQ(r.fake.synth.parts[0].preset, 0);
}

TEST(seq_ui_division_names) {
  char text[12];
  formatDivision(24, text, sizeof(text));
  CHECK(std::strcmp(text, "1/16") == 0);
  formatDivision(16, text, sizeof(text));
  CHECK(std::strcmp(text, "1/16T") == 0);
  formatDivision(96, text, sizeof(text));
  CHECK(std::strcmp(text, "1/4") == 0);
  CHECK_EQ(divisionTicks(divisionIndex(48) + 1), 64);
}

TEST(seq_ui_tracks_copy_user_preset_sounds) {
  Rig& r = *fresh();
  FakeSynth guitarBackend;
  auto owned = std::make_unique<GuitarSynth>(guitarBackend);
  GuitarSynth& library = *owned;
  library.selectFactory(10);
  library.setMacro(synth::Macro::Brightness, 75);
  library.saveUser(-1, "Bright Lead");
  r.mode.setSoundLibrary(&library);

  // Back from F01 wraps to the last user preset.
  r.keys("fn+3 down down down dec");
  const seq::Track& t = r.project.tracks[0];
  CHECK(t.synthCustom);
  CHECK(std::strcmp(t.synthName, "Bright Lead") == 0);
  CHECK(std::strcmp(r.mode.trackSoundName(0), "Bright Lead") == 0);
  synth::Preset heard;
  synth::applyMacros(synth::factoryPreset(10), library.sound().macros, heard);
  CHECK(synth::samePatch(t.synthPatch, heard.patches[0]));
  CHECK(r.fake.synth.parts[0].used);
  CHECK_EQ(r.fake.synth.parts[0].preset, -1);
  CHECK(synth::samePatch(r.fake.synth.parts[0].patch, heard.patches[0]));

  // Deleting the user preset leaves the project's copy playing.
  library.deleteUser(0);
  r.mode.applySynth();
  CHECK(synth::samePatch(r.fake.synth.parts[0].patch, heard.patches[0]));
  // Then stepping on goes to the first factory preset.
  r.keys("inc");
  CHECK(!r.project.tracks[0].synthCustom);
  CHECK_EQ(r.project.tracks[0].synthPreset, 0);
  r.mode.setSoundLibrary(nullptr);
}

TEST(seq_ui_synth_fx_from_a_user_preset) {
  Rig& r = *fresh();
  FakeSynth guitarBackend;
  auto owned = std::make_unique<GuitarSynth>(guitarBackend);
  GuitarSynth& library = *owned;
  library.selectFactory(3);
  library.setMacro(synth::Macro::ReverbMix, 90);
  library.saveUser(-1, "Wet Fog");
  r.mode.setSoundLibrary(&library);
  for (int i = 0; i < synth::kFactoryPresets; ++i) r.mode.stepSynthFx(1);
  CHECK(r.project.fxCustom);
  CHECK(std::strcmp(r.mode.synthFxName(), "Wet Fog") == 0);
  CHECK(std::fabs(r.fake.synth.fx.reverbMix - 0.9f) < 0.01f);
  r.mode.stepSynthFx(1);  // wraps to F01
  CHECK(!r.project.fxCustom);
  CHECK_EQ(r.project.internalPreset, 0);
  CHECK(synth::sameFx(r.fake.synth.fx, synth::factoryPreset(0).fx));
  r.mode.setSoundLibrary(nullptr);
}

// ---- Track modulators

TEST(seq_ui_track_page_opens_its_modulators) {
  Rig& r = *fresh();
  r.keys("fn+3");
  std::string downs;
  for (int i = 0; i < 30; ++i) downs += "down ";
  r.keys(downs.c_str());  // to the bottom: Modulators
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  // Source: Off -> LFO -> Envelope -> Motion, then its axis.
  r.keys("down inc inc inc");
  const seq::CcMod& m = r.project.tracks[0].mods[0];
  CHECK(m.source == seq::ModSource::Motion);
  r.keys("down down down down down down inc");  // past channel, CC, polarity, low, high
  CHECK(m.motion.axis == seq::MotionAxis::TiltY);
  // The channel follows the track, then counts 1 to 16.
  r.keys("up up up up up inc");
  CHECK_EQ(m.channel, 0);
  r.keys("dec dec");
  CHECK_EQ(m.channel, 15);
  // The modulator row picks another of the track's four.
  r.keys("up up inc");
  r.keys("down inc");
  CHECK(r.project.tracks[0].mods[1].source == seq::ModSource::Lfo);
  CHECK(r.project.tracks[0].mods[0].source == seq::ModSource::Motion);
  CHECK_EQ(r.fake.depth, 0);
  r.keys("back");
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(seq_ui_track_sound_brings_its_modulation) {
  Rig& r = *fresh();
  static FakeSynth backend;
  static GuitarSynth library(backend);
  library.selectFactory(3);
  library.setModParam(synth::Param::Mod1Source, static_cast<float>(synth::ModSource::TiltX));
  library.setModParam(synth::Param::Mod1Amount, 0.5f);
  const int slot = library.saveUser(-1, "Tilt pad");
  CHECK(slot >= 0);
  r.mode.setSoundLibrary(&library);
  // Track 1's sound, through the factory presets to the user one.
  for (int i = 0; i < synth::kFactoryPresets; ++i) r.mode.stepTrackSound(0, 1);
  const seq::Track& t = r.project.tracks[0];
  CHECK(t.synthCustom);
  CHECK(t.synthMod.route[0].source == synth::ModSource::TiltX);
  SynthSetup setup;
  r.mode.synthSetup(setup);
  CHECK(setup.parts[t.channel].mod.route[0].amount == 0.5f);
}

// ---- Solo, swing, copying patterns and the mixer ----

TEST(seq_ui_patterns_page_solo_and_copy) {
  Rig& r = *fresh();
  r.keys("2 s");
  CHECK(r.project.tracks[1].solo);
  CHECK(r.mode.anySolo());
  CHECK(r.project.silenced(0));
  r.keys("s");
  CHECK(!r.mode.anySolo());
  // c copies to the next pattern, straight away while that one's empty.
  r.mode.toggleStep(4);
  r.project.lengths[0][1] = 9;
  r.keys("c");
  CHECK(r.project.steps.find(1, 1, 4) != nullptr);
  CHECK_EQ(r.project.lengths[1][1], 9);
  // Over a pattern with steps, it asks first.
  r.project.steps.clearPattern(1);
  r.project.toggleNote(1, 6, 6, 40);
  r.keys("c");
  CHECK(r.project.steps.find(1, 1, 4) == nullptr);
  r.keys("n");
  CHECK(r.project.steps.find(1, 6, 6) != nullptr);
  r.keys("c y");
  CHECK(r.project.steps.find(1, 6, 6) == nullptr);
  CHECK(r.project.steps.find(1, 1, 4) != nullptr);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_project_page_swing_and_copy_to) {
  Rig& r = *fresh();
  r.keys("fn+5 down inc inc binc");  // Swing
  CHECK_EQ(r.project.swing, 57);
  r.keys("bdec bdec bdec");
  CHECK_EQ(r.project.swing, 50);
  r.mode.toggleStep(2);
  r.keys("down down down down down enter 1 2 enter");  // Copy pattern to 12
  CHECK(r.project.steps.find(11, 0, 2) != nullptr);
  r.keys("enter 1 enter");  // itself
  CHECK_EQ(r.project.steps.countPattern(0), 1);
  CHECK(r.mode.takeDirty());
  CHECK_EQ(r.fake.depth, 0);
}

TEST(seq_ui_track_page_solo) {
  Rig& r = *fresh();
  r.keys("fn+3 down down down down down down down down down enter");  // Solo, after Mute
  CHECK(r.project.tracks[0].solo);
}

TEST(seq_ui_mixer_levels_synth_tracks_only) {
  Rig& r = *fresh();
  r.keys("fn+4");
  CHECK_EQ(r.app.page(), 3);
  // Track 1 plays the synth.
  r.keys("dec dec");
  CHECK_EQ(r.project.tracks[0].synthLevel, 90);
  CHECK_EQ(r.fake.synth.parts[0].level, 90);
  // Track 2 is MIDI out: its fader does nothing.
  r.keys("right inc");
  CHECK_EQ(r.mode.track(), 1);
  CHECK_EQ(r.project.tracks[1].synthLevel, 100);
  r.keys("m s");
  CHECK(r.project.tracks[1].muted);
  CHECK(r.project.tracks[1].solo);
  r.keys("1 binc binc");
  CHECK_EQ(r.project.tracks[0].synthLevel, 100);
  CHECK_EQ(r.fake.depth, 0);
}
