#include <cmath>
#include <cstring>

#include "../tools/fake_synth.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "synth/macros.h"
#include "synth/patch.h"
#include "synth/synth.h"
#include "test.h"
#include "ui/app.h"
#include "ui/guitar_screens.h"
#include "ui/guitar_synth.h"

using namespace ui;
using synth::Macro;

namespace {

midi::Event cc(uint8_t ch, uint8_t num, uint8_t value) { return midi::Event::cc(ch, num, value); }
midi::Event pc(uint8_t ch, uint8_t program) {
  return {static_cast<uint8_t>(midi::kProgramChange | ch), program, 0};
}

using synth::sameFx;
using synth::samePatch;

struct Rig {
  FakeSystem system;
  FakeSynth backend;
  GuitarSynth guitar{backend};
  App app{system};
  PerformScreen perform{guitar};
  SoundScreen sound{guitar};
  GuitarSetupScreen setup{guitar};
  LearnScreen learn{guitar};
  MonitorScreen monitor{guitar};
  KeysScreen keys{guitar};
  ModScreen mod{guitar};
  uint32_t now = 1000;

  Rig() {
    app.addPage(&perform);
    app.addPage(&sound);
    app.addPage(&setup);
    app.addPage(&learn);
    app.addPage(&monitor);
    app.addPage(&keys);
    app.addPage(&mod);
    guitar.begin();
    app.tick(now);
  }
  void keys_(const char* script) {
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
};

}  // namespace

// ---- Macros ----

TEST(macros_unedited_preset_is_exact) {
  for (int i = 0; i < synth::kFactoryPresets; ++i) {
    const synth::Preset& base = synth::factoryPreset(i);
    synth::Preset out;
    synth::applyMacros(base, synth::presetMacros(base), out);
    bool same = sameFx(base.fx, out.fx);
    for (int v = 0; v < synth::kVoices; ++v) same &= samePatch(base.patches[v], out.patches[v]);
    CHECK(same);
  }
}

TEST(macros_brightness_moves_cutoff_by_octaves) {
  const synth::Preset& base = synth::factoryPreset(0);  // Tidal Strings, a Pad
  synth::Macros m = synth::presetMacros(base);
  m[Macro::Brightness] = 100;
  synth::Preset out;
  synth::applyMacros(base, m, out);
  CHECK(std::fabs(out.patches[0].cutoffHz - base.patches[0].cutoffHz * 4.0f) < 0.5f);
  m[Macro::Brightness] = 0;
  synth::applyMacros(base, m, out);
  CHECK(std::fabs(out.patches[0].cutoffHz - base.patches[0].cutoffHz / 4.0f) < 0.5f);
}

TEST(macros_effect_change_leaves_other_effects_exact) {
  const synth::Preset& base = synth::factoryPreset(0);
  synth::Macros m = synth::presetMacros(base);
  m[Macro::DelayTime] = 0;
  synth::Preset out;
  synth::applyMacros(base, m, out);
  CHECK(std::fabs(out.fx.delaySeconds - 0.05f) < 1e-4f);
  CHECK(out.fx.delayMix == base.fx.delayMix);
  CHECK(out.fx.reverbDecay == base.fx.reverbDecay);
}

TEST(macros_resonance_and_glide_only_where_they_apply) {
  const synth::Preset& fm = synth::factoryPreset(5);     // Tine EP
  const synth::Preset& mono = synth::factoryPreset(10);  // Glide Lead
  CHECK(!synth::macroApplies(Macro::Resonance, fm));
  CHECK(!synth::macroApplies(Macro::Glide, fm));
  CHECK(synth::macroApplies(Macro::Resonance, mono));
  CHECK(synth::macroApplies(Macro::Glide, mono));
}

TEST(macros_format) {
  char text[16];
  synth::formatMacro(Macro::Brightness, 50, text, sizeof(text));
  CHECK(std::strcmp(text, "0") == 0);
  synth::formatMacro(Macro::Brightness, 62, text, sizeof(text));
  CHECK(std::strcmp(text, "+12") == 0);
  synth::formatMacro(Macro::DelayMix, 35, text, sizeof(text));
  CHECK(std::strcmp(text, "35%") == 0);
  synth::formatMacro(Macro::DelayTime, 100, text, sizeof(text));
  CHECK(std::strcmp(text, "740 ms") == 0);
}

TEST(synth_update_preset_keeps_notes_sounding) {
  static synth::Synth s;
  s.prepare(32000.0f);
  s.setPreset(synth::factoryPreset(0));
  s.noteOnString(0, 0, 52, 100);
  float block[synth::kBlockSize];
  for (int i = 0; i < 20; ++i) s.renderBlock(block);
  CHECK_EQ(s.activeVoices(), 1);
  synth::Macros m = synth::presetMacros(synth::factoryPreset(0));
  m[Macro::Brightness] = 90;
  static synth::Preset changed;
  synth::applyMacros(synth::factoryPreset(0), m, changed);
  s.updatePreset(changed);
  for (int i = 0; i < 20; ++i) s.renderBlock(block);
  CHECK_EQ(s.activeVoices(), 1);
  CHECK(s.voice(0).gateOn());
}

// ---- Controller ----

TEST(guitar_begin_loads_sound_and_guitar) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.begin();
  CHECK_EQ(backend.loads, 1);
  CHECK(backend.lastFresh);
  CHECK_EQ(backend.configures, 1);
  CHECK(!g.edited());
}

TEST(guitar_step_wraps_through_user_presets) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.selectFactory(15);
  g.setMacro(Macro::Brightness, 70);
  CHECK_EQ(g.saveUser(3, "Dark"), 3);
  g.selectFactory(15);
  g.step(1);
  CHECK(g.sound().user);
  CHECK_EQ(g.sound().slot, 3);
  CHECK_EQ(g.macro(Macro::Brightness), 70);
  g.step(1);
  CHECK(!g.sound().user);
  CHECK_EQ(g.sound().base, 0);
  g.step(-1);
  CHECK(g.sound().user);
}

TEST(guitar_macro_edit_is_not_fresh) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.selectFactory(2);
  g.setMacro(Macro::ReverbMix, 80);
  CHECK(!backend.lastFresh);
  CHECK_EQ(backend.lastMacros[Macro::ReverbMix], 80);
  CHECK(g.edited());
  g.revert();
  CHECK(!g.edited());
  g.setMacro(Macro::ReverbMix, 900);
  CHECK_EQ(g.macro(Macro::ReverbMix), 100);
}

TEST(guitar_save_as_new_until_full) {
  FakeSynth backend;
  GuitarSynth g(backend);
  for (int i = 0; i < kUserPresets; ++i) CHECK_EQ(g.saveUser(-1, "x"), i);
  CHECK_EQ(g.saveUser(-1, "x"), -1);
  CHECK_EQ(g.userCount(), kUserPresets);
}

TEST(guitar_delete_current_user_preset_keeps_sound) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.selectFactory(4);
  g.setMacro(Macro::Attack, 20);
  const int slot = g.saveUser(-1, "Soft");
  g.deleteUser(slot);
  CHECK(!g.sound().user);
  CHECK_EQ(g.sound().base, 4);
  CHECK_EQ(g.macro(Macro::Attack), 20);
  CHECK(g.edited());
}

TEST(guitar_program_change) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.onMidi(pc(0, 7), MidiSource::Usb);
  CHECK_EQ(g.sound().base, 7);
  g.saveUser(2, "Mine");
  g.onMidi(pc(0, 3), MidiSource::Usb);
  g.onMidi(pc(0, 16 + 2), MidiSource::Usb);
  CHECK(g.sound().user);
  CHECK_EQ(g.sound().slot, 2);
  g.onMidi(pc(0, 16 + 9), MidiSource::Usb);  // empty slot: no change
  CHECK_EQ(g.sound().slot, 2);
  g.setProgramChange(false);
  g.onMidi(pc(0, 1), MidiSource::Usb);
  CHECK(g.sound().user);
}

TEST(guitar_learn_binds_next_cc) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.armLearn(Macro::DelayMix);
  g.onMidi(cc(2, 21, 0), MidiSource::Usb);
  CHECK(!g.learning());
  const LearnBinding* b = g.bindingFor(Macro::DelayMix);
  CHECK(b != nullptr);
  CHECK_EQ(b->cc, 21);
  CHECK_EQ(b->channel, 2);
  g.onMidi(cc(2, 21, 127), MidiSource::Usb);
  CHECK_EQ(g.macro(Macro::DelayMix), 100);
  g.onMidi(cc(2, 21, 64), MidiSource::Usb);
  CHECK_EQ(g.macro(Macro::DelayMix), 50);
  g.onMidi(cc(3, 21, 0), MidiSource::Usb);  // other channel
  CHECK_EQ(g.macro(Macro::DelayMix), 50);
}

TEST(guitar_learn_moves_a_control_to_the_new_macro) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.armLearn(Macro::DelayMix);
  g.onMidi(cc(0, 21, 0), MidiSource::Usb);
  g.armLearn(Macro::ReverbMix);
  g.onMidi(cc(0, 21, 0), MidiSource::Usb);
  CHECK(g.bindingFor(Macro::DelayMix) == nullptr);
  CHECK(g.bindingFor(Macro::ReverbMix) != nullptr);
  g.clearBinding(Macro::ReverbMix);
  CHECK(g.bindingFor(Macro::ReverbMix) == nullptr);
}

TEST(guitar_log_keeps_newest) {
  FakeSynth backend;
  GuitarSynth g(backend);
  for (int i = 0; i < kMidiLogSize + 5; ++i) {
    g.onMidi(midi::Event::noteOn(0, static_cast<uint8_t>(i), 100), MidiSource::Din);
  }
  g.onMidi(midi::Event::realtime(midi::kClock), MidiSource::Usb);  // not logged
  CHECK_EQ(g.logCount(), kMidiLogSize);
  CHECK_EQ(g.logTotal(), kMidiLogSize + 5);
  CHECK_EQ(g.logEntry(0).event.d1, kMidiLogSize + 4);
  CHECK_EQ(g.logEntry(1).event.d1, kMidiLogSize + 3);
}

TEST(guitar_blobs_round_trip) {
  FakeSynth backend;
  GuitarSynth a(backend);
  a.selectFactory(9);
  a.setMacro(Macro::Character, 77);
  a.saveUser(5, "Bass Mud");
  a.setMacro(Macro::Release, 12);
  synth::GuitarConfig c;
  c.mode = synth::PickupMode::Mono;
  c.baseChannel = 3;
  c.reverseStrings = true;
  c.bendRangeSemis = 24.0f;
  c.velocityGate = 8;
  c.holdoffMs = 12;
  a.setGuitar(c);
  a.armLearn(Macro::Brightness);
  a.onMidi(cc(0, 74, 1), MidiSource::Usb);
  a.setProgramChange(false);

  uint8_t sound[GuitarSynth::kSoundBlobSize];
  uint8_t users[GuitarSynth::kUserBlobSize];
  uint8_t guitar[GuitarSynth::kGuitarBlobSize];
  uint8_t learn[GuitarSynth::kLearnBlobSize];
  CHECK_EQ(a.encodeSound(sound, sizeof(sound)), GuitarSynth::kSoundBlobSize);
  CHECK_EQ(a.encodeUserPresets(users, sizeof(users)), GuitarSynth::kUserBlobSize);
  CHECK_EQ(a.encodeGuitar(guitar, sizeof(guitar)), GuitarSynth::kGuitarBlobSize);
  CHECK_EQ(a.encodeLearn(learn, sizeof(learn)), GuitarSynth::kLearnBlobSize);

  GuitarSynth b(backend);
  CHECK(b.decodeUserPresets(users, sizeof(users)));  // before the sound, which may use a slot
  CHECK(b.decodeSound(sound, sizeof(sound)));
  CHECK(b.decodeGuitar(guitar, sizeof(guitar)));
  CHECK(b.decodeLearn(learn, sizeof(learn)));
  CHECK(b.sound().user);
  CHECK_EQ(b.sound().slot, 5);
  CHECK_EQ(b.sound().base, 9);
  CHECK(std::strcmp(b.soundName(), "Bass Mud") == 0);
  CHECK_EQ(b.macro(Macro::Release), 12);
  CHECK(b.edited());
  CHECK(b.guitar().mode == synth::PickupMode::Mono);
  CHECK_EQ(b.guitar().baseChannel, 3);
  CHECK(b.guitar().reverseStrings);
  CHECK_EQ(static_cast<int>(b.guitar().bendRangeSemis), 24);
  CHECK_EQ(b.guitar().holdoffMs, 12);
  CHECK(!b.programChange());
  CHECK(b.bindingFor(Macro::Brightness) != nullptr);
}

TEST(guitar_bad_blobs_are_refused) {
  FakeSynth backend;
  GuitarSynth g(backend);
  const uint8_t junk[80] = {'X', 1};
  CHECK(!g.decodeSound(junk, sizeof(junk)));
  CHECK(!g.decodeUserPresets(junk, sizeof(junk)));
  CHECK(!g.decodeGuitar(junk, sizeof(junk)));
  CHECK(!g.decodeLearn(junk, sizeof(junk)));
  CHECK_EQ(g.sound().base, 0);
}

TEST(guitar_dirty_flags) {
  FakeSynth backend;
  GuitarSynth g(backend);
  CHECK_EQ(g.takeDirty(), 0);
  g.setMacro(Macro::Brightness, 60);
  CHECK_EQ(g.takeDirty(), GuitarSynth::kDirtySound);
  CHECK_EQ(g.takeDirty(), 0);
  g.saveUser(-1, "a");
  CHECK(g.takeDirty() & GuitarSynth::kDirtyUserPresets);
}

TEST(guitar_note_names) {
  char text[6];
  noteName(60, text, sizeof(text));
  CHECK(std::strcmp(text, "C4") == 0);
  noteName(42, text, sizeof(text));
  CHECK(std::strcmp(text, "F#2") == 0);
  noteName(0, text, sizeof(text));
  CHECK(std::strcmp(text, "C-1") == 0);
}

// ---- Screens ----

TEST(guitar_perform_arrows_change_preset) {
  Rig r;
  r.keys_("right right");
  CHECK_EQ(r.guitar.sound().base, 2);
  r.keys_("left dec");
  CHECK_EQ(r.guitar.sound().base, 0);
}

TEST(guitar_perform_enter_opens_list) {
  Rig r;
  r.keys_("enter down down enter");
  CHECK_EQ(r.guitar.sound().base, 2);
  CHECK_EQ(r.app.stackDepth(), 0);
}

TEST(guitar_sound_page_edits_macro) {
  Rig r;
  r.keys_("tab inc inc binc");
  CHECK_EQ(r.guitar.macro(Macro::Brightness), 62);
}

TEST(guitar_sound_page_save_as_new_names_preset) {
  Rig r;
  // Down past the macros (Glide is n/a on Tidal Strings) to Save as new.
  r.keys_("tab down down down down down down down down down down down");
  r.keys_("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  // Clear the suggested name, then type one.
  for (int i = 0; i < 16; ++i) r.key(kKeyDelete, true);
  RawKey shiftM;
  shiftM.key = 'm';
  shiftM.shift = true;
  r.app.handleKey(shiftM);
  r.key('u', true);
  r.key('d', true);
  r.key(kKeyEnter, true);
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK(r.guitar.sound().user);
  CHECK(std::strcmp(r.guitar.soundName(), "Mud") == 0);
}

// ---- Mod page ----

TEST(guitar_mod_page_routes_tilt_to_cutoff) {
  Rig r;
  // Page 7, then down to Route 1's source: past the six LFO rows.
  r.keys_("fn+7 down down down down down down");
  r.keys_("inc inc inc");  // Off -> LFO 1 -> LFO 2 -> Tilt X
  CHECK(r.guitar.sound().mod.route[0].source == synth::ModSource::TiltX);
  r.keys_("down");  // target, Cutoff by default
  r.keys_("down binc binc dec");  // amount 0.19
  CHECK(std::fabs(r.guitar.sound().mod.route[0].amount - 0.19f) < 1e-6f);
  // The engine hears it, and it's an edit of the preset.
  CHECK(r.backend.lastPreset.mod.route[0].source == synth::ModSource::TiltX);
  CHECK(r.backend.lastPreset.mod.route[0].amount == r.guitar.sound().mod.route[0].amount);
  CHECK(r.guitar.edited());
  // Saving keeps it with the sound; reverting goes back to the preset's.
  const int slot = r.guitar.saveUser(-1, "Tilted");
  CHECK(r.guitar.user(slot).preset.mod.route[0].source == synth::ModSource::TiltX);
  CHECK(!r.guitar.edited());
  r.guitar.selectFactory(0);
  CHECK(!r.guitar.sound().mod.active());
  r.guitar.selectUser(slot);
  CHECK(r.guitar.sound().mod.route[0].source == synth::ModSource::TiltX);
}

TEST(guitar_mod_page_choices_wrap_and_rates_step) {
  Rig r;
  r.keys_("fn+7");
  r.keys_("dec");  // LFO 1 shape: Sine back round to Smooth
  CHECK(r.guitar.sound().mod.lfo[0].shape == synth::LfoShape::Smooth);
  r.keys_("down down");  // rate, 1Hz
  r.keys_("binc");       // half an octave up
  CHECK(std::fabs(r.guitar.sound().mod.lfo[0].rateHz - 1.41421f) < 1e-3f);
  for (int i = 0; i < 40; ++i) r.keys_("binc");
  CHECK(r.guitar.sound().mod.lfo[0].rateHz == 20.0f);  // its top
  r.guitar.revert();
  CHECK(r.guitar.sound().mod.lfo[0].shape == synth::LfoShape::Sine);
  CHECK(!r.guitar.edited());
}

TEST(guitar_mod_page_levels_the_board) {
  Rig r;
  r.keys_("fn+7 up");  // the meters are info without a sensor, so this stays on LFO 1
  r.keys_("enter");
  CHECK_EQ(r.backend.levels, 0);
  r.backend.motionNow.present = true;
  r.backend.motionNow.tiltX = 0.5f;
  r.keys_("up enter");  // past the shake meter, to tilt
  CHECK_EQ(r.backend.levels, 1);
}

TEST(guitar_sound_keeps_its_modulation_across_a_restart) {
  Rig a;
  a.guitar.selectFactory(4);
  a.guitar.setModParam(synth::Param::Mod2Source, static_cast<float>(synth::ModSource::Shake));
  a.guitar.setModParam(synth::Param::Mod2Amount, -0.5f);
  uint8_t blob[GuitarSynth::kSoundBlobSize];
  CHECK_EQ(a.guitar.encodeSound(blob, sizeof(blob)), GuitarSynth::kSoundBlobSize);
  Rig b;
  CHECK(b.guitar.decodeSound(blob, sizeof(blob)));
  CHECK(b.guitar.sound().mod.route[1].source == synth::ModSource::Shake);
  CHECK(b.guitar.sound().mod.route[1].amount == -0.5f);
  // A sound saved before modulation takes the preset's.
  Rig c;
  CHECK(c.guitar.decodeSound(blob, GuitarSynth::kSoundBlobSizeV1));
  CHECK_EQ(c.guitar.sound().base, 4);
  CHECK(!c.guitar.sound().mod.active());
}

TEST(guitar_setup_page_changes_config) {
  Rig r;
  r.keys_("tab tab enter");  // pickup mode Auto -> Mono
  CHECK(r.backend.guitar.mode == synth::PickupMode::Mono);
  r.keys_("down inc");  // first channel, skipping the info row
  CHECK_EQ(r.backend.guitar.baseChannel, 1);
}

TEST(guitar_learn_page_arms_and_clears) {
  Rig r;
  r.keys_("fn+4 down enter");
  CHECK(r.guitar.learning());
  CHECK(r.guitar.learnTarget() == Macro::Brightness);
  r.guitar.onMidi(cc(0, 74, 10), MidiSource::Usb);
  CHECK(r.guitar.bindingFor(Macro::Brightness) != nullptr);
  r.key(kKeyDelete, true);
  CHECK(r.guitar.bindingFor(Macro::Brightness) == nullptr);
  r.keys_("enter tab");  // leaving the page cancels learning
  CHECK(!r.guitar.learning());
}

TEST(guitar_keys_page_plays_and_releases) {
  Rig r;
  r.keys_("fn+6");
  r.key('a', true);
  r.key('w', true);
  CHECK_EQ(r.backend.notes.size(), 2u);
  CHECK_EQ(r.backend.notes[0].note, 60);
  CHECK_EQ(r.backend.notes[1].note, 61);
  r.key('=', true);  // octave up while held
  r.key('a', false);
  CHECK_EQ(r.backend.notes.back().note, 60);
  CHECK(!r.backend.notes.back().on);
  r.key('a', true);
  CHECK_EQ(r.backend.notes.back().note, 72);
  // Leaving the page lets go of everything still held.
  r.keys_("tab");
  int on = 0;
  for (const FakeSynth::Note& n : r.backend.notes) on += n.on ? 1 : -1;
  CHECK_EQ(on, 0);
}

TEST(guitar_keys_page_arrows_need_fn) {
  Rig r;
  r.keys_("fn+6");
  r.key(';', true);  // a note, not Up
  CHECK_EQ(r.backend.notes.size(), 1u);
  CHECK_EQ(r.backend.notes[0].note, 76);
}

namespace {

bool samePreset(const synth::Preset& a, const synth::Preset& b) {
  if (a.perString != b.perString || !sameFx(a.fx, b.fx)) return false;
  for (int i = 0; i < synth::kVoices; ++i) {
    if (!samePatch(a.patches[i], b.patches[i])) return false;
  }
  return true;
}

}  // namespace

TEST(guitar_user_presets_hand_their_whole_sound_to_the_engine) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.selectFactory(13);
  CHECK(samePreset(backend.lastPreset, synth::factoryPreset(13)));
  g.setMacro(Macro::Brightness, 70);
  const int slot = g.saveUser(-1, "Layers");
  g.selectFactory(2);
  CHECK(g.selectUser(slot));
  CHECK(samePreset(backend.lastPreset, synth::factoryPreset(13)));
  CHECK_EQ(backend.lastMacros[Macro::Brightness], 70);
  CHECK(samePreset(g.user(slot).preset, synth::factoryPreset(13)));

  // Saving a user sound as new copies its preset, not the factory one it came from.
  const int copy = g.saveUser(-1, "Layers 2");
  CHECK(samePreset(g.user(copy).preset, g.user(slot).preset));
  CHECK_EQ(g.user(copy).base, 13);
}

TEST(guitar_user_presets_v2_keep_whole_sounds) {
  FakeSynth backend;
  GuitarSynth a(backend);
  a.selectFactory(6);
  a.saveUser(3, "Bells");
  // Change the stored sound the way an import would, to see it survive the blob.
  synth::Preset odd = synth::factoryPreset(6);
  odd.patches[0].fmRatio = 7.25f;
  odd.fx.reverbMix = 0.9f;
  uint8_t users[GuitarSynth::kUserBlobSize];
  CHECK_EQ(a.encodeUserPresets(users, sizeof(users)), GuitarSynth::kUserBlobSize);
  // Patch slot 3's preset in the blob directly.
  uint8_t* record = users + 2 + 3 * GuitarSynth::kUserRecord;
  synth::encodePreset(odd, record + GuitarSynth::kUserRecordV1, synth::kPresetBytes);

  GuitarSynth b(backend);
  CHECK(b.decodeUserPresets(users, sizeof(users)));
  CHECK(b.user(3).used);
  CHECK(std::strcmp(b.user(3).name, "Bells") == 0);
  CHECK(b.user(3).preset.patches[0].fmRatio == 7.25f);
  CHECK(b.user(3).preset.fx.reverbMix == 0.9f);
  CHECK(!b.user(2).used);
  CHECK(!b.decodeUserPresets(users, sizeof(users) - 1));
}

TEST(guitar_user_presets_keep_their_modulation) {
  FakeSynth backend;
  GuitarSynth a(backend);
  a.selectFactory(2);
  a.saveUser(4, "Tilt");
  synth::Preset tilted = synth::factoryPreset(2);
  tilted.mod.route[1] = {synth::ModSource::TiltY, synth::ModTarget::Pitch, 0.25f};
  uint8_t users[GuitarSynth::kUserBlobSize];
  a.encodeUserPresets(users, sizeof(users));
  synth::encodePreset(tilted, users + 2 + 4 * GuitarSynth::kUserRecord + GuitarSynth::kUserRecordV1,
                      synth::kPresetBytes);
  GuitarSynth b(backend);
  CHECK(b.decodeUserPresets(users, sizeof(users)));
  CHECK(b.user(4).preset.mod.route[1].source == synth::ModSource::TiltY);
  CHECK(b.user(4).preset.mod.route[1].amount == 0.25f);
}

TEST(guitar_user_presets_v2_read_without_modulation) {
  // Version 2: records as now, holding a preset from before modulation (binary version 1).
  constexpr int kRecord = GuitarSynth::kUserRecordV2;
  uint8_t blob[2 + kUserPresets * kRecord] = {};
  blob[0] = 'U';
  blob[1] = 2;
  synth::Preset odd = synth::factoryPreset(6);
  odd.patches[0].fmRatio = 7.25f;
  uint8_t preset[synth::kPresetBytes];
  synth::encodePreset(odd, preset, sizeof(preset));
  preset[0] = 1;  // the version before modulation, which stops after the patches
  uint8_t* record = blob + 2 + 3 * kRecord;
  record[0] = 1;
  std::memcpy(record + 1, "Bells", 5);
  record[1 + kPresetNameLength] = 6;
  std::memcpy(record + GuitarSynth::kUserRecordV1, preset, synth::kPresetBytesV1);

  FakeSynth backend;
  GuitarSynth b(backend);
  CHECK(b.decodeUserPresets(blob, sizeof(blob)));
  CHECK(b.user(3).used);
  CHECK(std::strcmp(b.user(3).name, "Bells") == 0);
  CHECK(b.user(3).preset.patches[0].fmRatio == 7.25f);
  CHECK(!b.user(3).preset.mod.active());
  CHECK(!b.decodeUserPresets(blob, sizeof(blob) - 1));
}

TEST(guitar_user_presets_v1_become_their_factory_sound) {
  // Version 1: 'U', 1, then per slot used, name[16], base, macros[12], spare.
  constexpr int kRecord = GuitarSynth::kUserRecordV1;
  uint8_t v1[2 + kUserPresets * kRecord] = {'U', 1};
  uint8_t* r = v1 + 2 + 4 * kRecord;
  r[0] = 1;
  std::memcpy(r + 1, "Old Fog\0junk", 12);
  r[1 + kPresetNameLength] = 3;
  for (int i = 0; i < synth::kMacroCount; ++i) r[2 + kPresetNameLength + i] = 50;
  r[2 + kPresetNameLength] = 90;  // brightness
  FakeSynth backend;
  GuitarSynth g(backend);
  CHECK(g.decodeUserPresets(v1, sizeof(v1)));
  CHECK(g.user(4).used);
  CHECK(!g.user(4).imported);
  CHECK(std::strcmp(g.user(4).name, "Old Fog") == 0);
  CHECK_EQ(g.user(4).base, 3);
  CHECK(samePreset(g.user(4).preset, synth::factoryPreset(3)));
  CHECK(g.selectUser(4));
  CHECK_EQ(backend.lastMacros[Macro::Brightness], 90);
  CHECK(samePreset(backend.lastPreset, synth::factoryPreset(3)));
}

TEST(guitar_exports_the_sound_as_heard_and_imports_it_back) {
  FakeSynth backend;
  GuitarSynth g(backend);
  g.selectFactory(11);
  g.setMacro(Macro::Brightness, 80);
  CHECK(g.exportSd("Acid Bright") == GuitarSynth::SdResult::Ok);
  const std::string& text = backend.sdPresets["Acid Bright"];
  CHECK(text.find("name = Acid Bright\n") != std::string::npos);
  CHECK(text.find("engine = mono\n") != std::string::npos);

  int slot = -1;
  CHECK(g.importSd("Acid Bright", &slot) == GuitarSynth::SdResult::Ok);
  CHECK_EQ(slot, 0);
  const UserPreset& u = g.user(0);
  CHECK(u.imported);
  CHECK(std::strcmp(u.name, "Acid Bright") == 0);
  synth::Preset heard;
  synth::applyMacros(synth::factoryPreset(11), g.sound().macros, heard);
  // Brightness baked into the cutoff, and the macros back where they change nothing.
  CHECK(std::fabs(u.preset.patches[0].cutoffHz - heard.patches[0].cutoffHz) < 0.01f);
  CHECK_EQ(u.macros[Macro::Brightness], 50);
}

TEST(guitar_import_replaces_the_preset_with_that_name) {
  FakeSynth backend;
  GuitarSynth g(backend);
  backend.sdPresets["file one"] = "name = Mine\nengine = fm\nfm.ratio = 2\n";
  backend.sdPresets["file two"] = "name = Mine\nengine = fm\nfm.ratio = 5\n";
  int a = -1;
  int b = -1;
  CHECK(g.importSd("file one", &a) == GuitarSynth::SdResult::Ok);
  CHECK(g.selectUser(a));
  CHECK(g.importSd("file two", &b) == GuitarSynth::SdResult::Ok);
  CHECK_EQ(a, b);
  CHECK_EQ(g.userCount(), 1);
  // It was playing, so the new sound plays.
  CHECK(backend.lastPreset.patches[0].fmRatio == 5.0f);
  CHECK(backend.lastFresh);
}

TEST(guitar_import_names_and_failures) {
  FakeSynth backend;
  GuitarSynth g(backend);
  backend.sdPresets["No Name Line"] = "cutoff = 500\n";
  backend.sdPresets["junk"] = "just some words\n";
  int slot = -1;
  CHECK(g.importSd("No Name Line", &slot) == GuitarSynth::SdResult::Ok);
  CHECK(std::strcmp(g.user(slot).name, "No Name Line") == 0);
  CHECK(g.importSd("junk") == GuitarSynth::SdResult::Unreadable);
  CHECK(g.importSd("missing") == GuitarSynth::SdResult::Unreadable);
  for (int i = 1; i < kUserPresets; ++i) g.saveUser(-1, "x");
  backend.sdPresets["Another"] = "name = Another\ncutoff = 600\n";
  CHECK(g.importSd("Another") == GuitarSynth::SdResult::Full);
  backend.card = false;
  CHECK(g.importSd("Another") == GuitarSynth::SdResult::NoCard);
  CHECK(g.exportSd("x") == GuitarSynth::SdResult::NoCard);
}

TEST(guitar_deleting_an_imported_preset_falls_back_to_a_factory_one) {
  FakeSynth backend;
  GuitarSynth g(backend);
  backend.sdPresets["Odd"] = "name = Odd\nengine = fm\nfm.ratio = 9\n";
  int slot = -1;
  g.importSd("Odd", &slot);
  g.selectUser(slot);
  g.deleteUser(slot);
  CHECK(!g.sound().user);
  CHECK(samePreset(backend.lastPreset, synth::factoryPreset(g.sound().base)));
  CHECK(!g.edited());
}
