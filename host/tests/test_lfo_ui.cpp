#include <cstdio>
#include <cstring>

#include "../tools/fake_seq.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "seq/project.h"
#include "seq/project_io.h"
#include "seq/sequencer.h"
#include "test.h"
#include "ui/app.h"
#include "ui/lfo_mode.h"
#include "ui/lfo_screens.h"
#include "ui/profiles.h"
#include "ui/seq_mode.h"
#include "ui/seq_screens.h"

using namespace ui;

namespace {

const char kMinilogue[] =
    "# A test synth\n"
    "name = Minilogue XD\n"
    "channel = 3\n"
    "port = midi\n"
    "43 = Cutoff\n"
    "44 = Resonance   # trailing comment\n"
    "oops\n"
    "200 = Too high\n";

Profile parse(const char* text, bool* ok = nullptr, int* errorLine = nullptr) {
  Profile p;
  const bool result = parseProfile(text, static_cast<int>(std::strlen(text)), p, errorLine);
  if (ok) *ok = result;
  return p;
}

struct LfoRig {
  seq::Project project;
  FakeSeq fake;
  seq::Sequencer sequencer{project, fake};
  LfoMode lfo{project, sequencer, fake};
  FakeSystem system;
  App app{system};
  LfoPickerScreen picker{lfo};
  LfoSlotsScreen slots{lfo, picker};
  LfoEditScreen edit{lfo, picker};
  LfoScopeScreen scope{lfo};
  LfoClockScreen clock{lfo};
  LfoProjectScreen projectPage{lfo};
  uint32_t now = 1000;

  LfoRig() {
    app.addPage(&slots);
    app.addPage(&edit);
    app.addPage(&scope);
    app.addPage(&clock);
    app.addPage(&projectPage);
    lfo.begin();
    app.tick(now);
  }
  void keys(const char* script) {
    for (const RawKey& k : parseKeys(script)) {
      app.handleKey(k);
      now += 50;
      app.tick(now);
    }
  }
  void ticks(int count) {
    for (int i = 0; i < count; ++i) sequencer.advanceMicros(5209);  // a tick at 120 BPM
  }
  int ccCount(uint8_t channel, uint8_t cc) const {
    int n = 0;
    for (const midi::Event& e : fake.sent) {
      if (e.type() == midi::kControlChange && e.channel() == channel && e.d1 == cc) ++n;
    }
    return n;
  }
};

LfoRig* freshLfo() {
  static LfoRig* rig = nullptr;
  delete rig;
  rig = new LfoRig();
  return rig;
}

}  // namespace

// ---- Profiles ----

TEST(profile_parses_file) {
  bool ok = false;
  int errorLine = 0;
  const Profile p = parse(kMinilogue, &ok, &errorLine);
  CHECK(ok);
  CHECK(std::strcmp(p.name, "Minilogue XD") == 0);
  CHECK_EQ(p.channel, 2);
  CHECK(p.port == ProfilePort::Midi);
  CHECK_EQ(p.ccCount, 2);
  CHECK(std::strcmp(p.nameFor(43), "Cutoff") == 0);
  CHECK(std::strcmp(p.nameFor(44), "Resonance") == 0);
  CHECK(p.nameFor(45) == nullptr);
  CHECK_EQ(errorLine, 7);  // "oops", the first bad line
}

TEST(profile_needs_a_name) {
  bool ok = true;
  parse("channel = 2\n74 = Cutoff\n", &ok);
  CHECK(!ok);
}

TEST(profile_synth_port_and_crlf) {
  const Profile p = parse("name=Mine\r\nport = SYNTH\r\n74=Bright\r\n");
  CHECK(p.port == ProfilePort::Synth);
  CHECK(std::strcmp(p.nameFor(74), "Bright") == 0);
}

TEST(profile_library_built_ins) {
  ProfileLibrary lib;
  CHECK_EQ(lib.count(), kBuiltInProfiles);
  CHECK(std::strcmp(lib.at(kOutputMidi).name, "MIDI out") == 0);
  CHECK(lib.internal(kOutputSynth));
  CHECK(!lib.internal(kOutputMidi));
  CHECK(std::strcmp(lib.ccName(kOutputSynth, 74), "Brightness") == 0);
  CHECK(std::strcmp(lib.at(40).name, "MIDI out") == 0);  // out of range
  // Text profiles have their own limit, and devices fill the rest.
  for (int i = lib.count(); i < kMaxTextProfiles; ++i) CHECK(lib.add(Profile{}));
  CHECK(!lib.add(Profile{}));
  for (int i = lib.count(); i < kMaxProfiles; ++i) CHECK(lib.addDevice("Box", i));
  CHECK(!lib.addDevice("Box", 99));
}

TEST(profile_format_cc) {
  profiles().clearLoaded();
  profiles().add(parse(kMinilogue));
  char text[24];
  formatCc(2, 43, text, sizeof(text));
  CHECK(std::strcmp(text, "43 Cutoff") == 0);
  formatCc(2, 50, text, sizeof(text));
  CHECK(std::strcmp(text, "CC50") == 0);
  profiles().clearLoaded();
}

TEST(profile_routes_sequencer_tracks) {
  static seq::Project project;
  project.reset();
  FakeSeq fake;
  seq::Sequencer sequencer(project, fake);
  SeqMode mode(project, sequencer, fake);
  profiles().clearLoaded();
  profiles().add(parse("name = Inside\nport = synth\nchannel = 9\n"));
  project.tracks[3].profile = 2;
  project.tracks[3].channel = 8;
  CHECK(mode.channelInternal(8));
  project.tracks[3].profile = kOutputMidi;
  CHECK(!mode.channelInternal(8));
  profiles().clearLoaded();
}

TEST(profile_track_page_takes_profile_channel) {
  static seq::Project project;
  project.reset();
  FakeSeq fake;
  seq::Sequencer sequencer(project, fake);
  SeqMode mode(project, sequencer, fake);
  mode.begin();
  FakeSystem system;
  App app(system);
  TrackScreen track(mode);
  app.addPage(&track);
  profiles().clearLoaded();
  profiles().add(parse(kMinilogue));
  for (const RawKey& k : parseKeys("down inc")) app.handleKey(k);  // Synth -> Minilogue
  CHECK_EQ(project.tracks[0].profile, 2);
  CHECK_EQ(project.tracks[0].channel, 2);
  profiles().clearLoaded();
}

// ---- LFO mode ----

TEST(lfo_begin_starts_internal_clock) {
  LfoRig& r = *freshLfo();
  CHECK(r.lfo.playing());
  for (int s = 0; s < kLfoSlots; ++s) CHECK(r.lfo.mod(s).source == seq::ModSource::Off);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(lfo_slot_sends_cc) {
  LfoRig& r = *freshLfo();
  seq::CcMod& m = r.lfo.mod(5);
  m.source = seq::ModSource::Lfo;
  m.cc = 43;
  m.channel = 2;
  m.lfo.periodTicks = 96;
  r.ticks(200);
  CHECK(r.ccCount(2, 43) > 10);
  CHECK(r.lfo.value(5) >= 0);
}

TEST(lfo_notes_fire_envelopes_without_passing_through) {
  LfoRig& r = *freshLfo();
  seq::CcMod& m = r.lfo.mod(9);
  m.source = seq::ModSource::Envelope;
  m.cc = 44;
  m.channel = 1;
  m.env.attackTicks = 0;
  m.env.decayTicks = 0;
  m.env.sustain = 100;
  r.lfo.setInputChannel(4);
  r.lfo.input(midi::Event::noteOn(3, 60, 100));  // wrong channel
  r.ticks(10);
  CHECK_EQ(r.ccCount(1, 44), 0);
  r.lfo.input(midi::Event::noteOn(4, 60, 100));
  r.ticks(10);
  CHECK_EQ(r.lfo.value(9), 127);
  r.lfo.input(midi::Event::noteOff(4, 60));
  r.ticks(200);
  CHECK_EQ(r.lfo.value(9), 0);
  for (const midi::Event& e : r.fake.sent) CHECK(!e.isNoteOn());
}

TEST(lfo_clock_out_only_when_asked) {
  LfoRig& r = *freshLfo();
  const midi::Event clock = midi::Event::realtime(midi::kClock);
  CHECK(!r.lfo.shouldSend(clock));
  CHECK(r.lfo.shouldSend(midi::Event::cc(0, 1, 2)));
  r.lfo.setSendClock(true);
  CHECK(r.lfo.shouldSend(clock));
  r.lfo.setExternalClock(true);
  CHECK(!r.lfo.shouldSend(clock));  // never echo an external clock
}

TEST(lfo_external_clock_follows_start) {
  LfoRig& r = *freshLfo();
  r.lfo.setExternalClock(true);
  CHECK(!r.lfo.playing());
  r.lfo.input(midi::Event::realtime(midi::kStart));
  CHECK(r.lfo.playing());
  r.lfo.setExternalClock(false);
  CHECK(r.lfo.playing());
}

TEST(lfo_working_copy_round_trip) {
  LfoRig& r = *freshLfo();
  r.lfo.mod(15).source = seq::ModSource::Envelope;
  r.lfo.mod(15).cc = 99;
  r.lfo.setBpm(9000);
  CHECK(r.lfo.saveWorking());
  CHECK_EQ(r.fake.lockedWrites, 0);
  r.lfo.resetSlots();
  CHECK(r.lfo.mod(15).source == seq::ModSource::Off);
  r.lfo.begin();
  CHECK(r.lfo.mod(15).source == seq::ModSource::Envelope);
  CHECK_EQ(r.lfo.mod(15).cc, 99);
  CHECK_EQ(r.project.bpmHundredths, 9000);
}

TEST(lfo_settings_blob) {
  LfoRig& r = *freshLfo();
  r.lfo.setInputChannel(7);
  r.lfo.setSendClock(true);
  r.lfo.setProfile(3, 1);
  uint8_t blob[LfoMode::kSettingsBlobSize];
  CHECK_EQ(r.lfo.encodeSettings(blob, sizeof(blob)), LfoMode::kSettingsBlobSize);
  LfoRig& other = *freshLfo();
  CHECK(other.lfo.decodeSettings(blob, sizeof(blob)));
  CHECK_EQ(other.lfo.settings().inputChannel, 7);
  CHECK(other.lfo.settings().sendClock);
  CHECK_EQ(other.lfo.profile(3), 1);
  const uint8_t junk[30] = {'X'};
  CHECK(!other.lfo.decodeSettings(junk, sizeof(junk)));
}

TEST(lfo_scope_history) {
  LfoRig& r = *freshLfo();
  CHECK_EQ(r.lfo.history(0, 0), -1);
  r.lfo.mod(0).source = seq::ModSource::Lfo;
  r.lfo.mod(0).lfo.shape = seq::LfoShape::Square;
  r.ticks(4);
  r.lfo.sample();
  CHECK_EQ(r.lfo.history(0, 0), r.lfo.value(0));
  CHECK_EQ(r.lfo.history(1, 0), -1);  // slot 1 is off
  CHECK_EQ(r.lfo.history(0, 1), -1);  // only one sample so far
}

TEST(lfo_tick_names_and_steps) {
  char text[16];
  formatTicks(24, text, sizeof(text));
  CHECK(std::strcmp(text, "1/16") == 0);
  formatTicks(16, text, sizeof(text));
  CHECK(std::strcmp(text, "1/16T") == 0);
  formatTicks(384, text, sizeof(text));
  CHECK(std::strcmp(text, "1 bar") == 0);
  formatTicks(1536, text, sizeof(text));
  CHECK(std::strcmp(text, "4 bars") == 0);
  formatTicks(0, text, sizeof(text));
  CHECK(std::strcmp(text, "0") == 0);
  CHECK_EQ(nextLfoPeriod(384, 1), 768);
  CHECK_EQ(nextLfoPeriod(24, -1), 24);
  CHECK_EQ(nextLfoPeriod(100, 1), 192);  // off the list: the next one up
  CHECK_EQ(nextLfoPeriod(100, -1), 96);
  CHECK_EQ(nextEnvTime(0, 1), 6);
  CHECK_EQ(nextEnvTime(40000, -1), 1536);
}

// ---- LFO screens ----

TEST(lfo_slots_page_keys) {
  LfoRig& r = *freshLfo();
  r.keys("down down");
  CHECK_EQ(r.lfo.slot(), 2);
  r.keys("right");  // the other page of 8
  CHECK_EQ(r.lfo.slot(), 10);
  r.keys("space");
  CHECK(!r.lfo.playing());
  r.keys("inc");
  CHECK_EQ(r.project.bpmHundredths, 12100);
  r.keys("enter");
  CHECK_EQ(r.app.page(), 1);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(lfo_edit_page_sets_up_slot) {
  LfoRig& r = *freshLfo();
  r.keys("fn+2 down inc");  // Source: Off -> LFO (the Now row is skipped)
  CHECK(r.lfo.mod(0).source == seq::ModSource::Lfo);
  r.keys("down down inc down binc");  // Channel 2, then CC +10
  CHECK_EQ(r.lfo.mod(0).channel, 1);
  CHECK_EQ(r.lfo.mod(0).cc, 80);
  r.keys("down down down down down inc");  // Polarity, Low, High, Shape, Period: 1 -> 2 bars
  CHECK_EQ(r.lfo.mod(0).lfo.periodTicks, 768);
  CHECK(r.lfo.takeDirty());
  CHECK_EQ(r.fake.depth, 0);
}

TEST(lfo_project_page_reset_needs_confirm) {
  LfoRig& r = *freshLfo();
  r.lfo.mod(4).source = seq::ModSource::Lfo;
  r.keys("fn+5 down down enter");
  CHECK(r.lfo.mod(4).source == seq::ModSource::Lfo);
  r.lfo.saveSd("rig");
  r.keys("y");
  CHECK(r.lfo.mod(4).source == seq::ModSource::Off);
  // It's a new project, so saving it doesn't offer the old one's name.
  CHECK_EQ(r.lfo.sdName()[0], '\0');
}

TEST(lfo_clock_page_input_channel_cycles) {
  LfoRig& r = *freshLfo();
  r.keys("fn+4 down down down down inc");
  CHECK_EQ(r.lfo.settings().inputChannel, 0);
  r.keys("dec dec");
  CHECK_EQ(r.lfo.settings().inputChannel, 15);
}

TEST(profile_example_file_in_repo_parses) {
  // Run from host/, as `make test` does.
  FILE* f = std::fopen("../profiles/example-gm-synth.txt", "rb");
  CHECK(f != nullptr);
  if (!f) return;
  char text[4096];
  const int n = static_cast<int>(std::fread(text, 1, sizeof(text), f));
  std::fclose(f);
  Profile p;
  int badLine = 0;
  CHECK(parseProfile(text, n, p, &badLine));
  CHECK_EQ(badLine, 0);
  CHECK(std::strcmp(p.name, "Example GM synth") == 0);
  CHECK_EQ(p.channel, 0);
  CHECK_EQ(p.ccCount, 9);
  CHECK(std::strcmp(p.nameFor(74), "Cutoff") == 0);
}

TEST(lfo_edit_page_sets_up_motion) {
  LfoRig& r = *freshLfo();
  r.keys("fn+2 down inc inc inc");  // Source: Off -> LFO -> Envelope -> Motion
  CHECK(r.lfo.mod(0).source == seq::ModSource::Motion);
  // Motion has one setting of its own, after Polarity, Low and High.
  r.keys("down down down down down down down inc inc");
  CHECK(r.lfo.mod(0).motion.axis == seq::MotionAxis::Shake);
  // It moves its CC while the transport is stopped.
  r.sequencer.setMotion(0.0f, 0.0f, 1.0f, 0);
  r.ticks(4);
  CHECK_EQ(r.lfo.value(0), 127);
  // An envelope can fire on a shake.
  r.keys("up up up up up up up dec");  // back to Envelope
  CHECK(r.lfo.mod(0).source == seq::ModSource::Envelope);
  r.keys("down down down down down down down dec");  // Trigger: Every note -> Each shake
  CHECK(r.lfo.mod(0).env.trigger == seq::EnvTrigger::Shake);
}

// ---- Projects on the SD card ----

TEST(lfo_project_page_saves_and_opens) {
  LfoRig& r = *freshLfo();
  seq::CcMod& m = r.lfo.mod(9);
  m.source = seq::ModSource::Lfo;
  m.cc = 43;
  m.channel = 2;
  m.low = 100;
  m.high = 20;
  m.lfo.periodTicks = 768;
  r.lfo.setBpm(9700);
  r.lfo.setInputChannel(4);
  r.lfo.setSendClock(true);
  r.lfo.setProfile(9, 1);
  r.keys("fn+5 enter r i g ? 1 enter");
  CHECK_EQ(r.fake.sdFiles.count("rig1"), 1u);
  CHECK(std::strcmp(r.lfo.sdName(), "rig1") == 0);
  CHECK_EQ(r.fake.lockedWrites, 0);

  // Another name that's on the card asks first.
  r.fake.sdFiles["other"] = {1, 2, 3};
  r.keys("enter del del del del o t h e r enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  r.keys("back");
  CHECK_EQ(r.fake.sdFiles["other"].size(), 3u);

  r.keys("down down enter y");  // Reset all slots
  r.lfo.setBpm(12000);
  r.lfo.setInputChannel(0xFF);
  r.lfo.setSendClock(false);
  r.lfo.takeDirty();
  r.lfo.takeSettingsDirty();
  r.keys("up enter down enter y");  // Open: other, then rig1
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK(std::strcmp(r.lfo.sdName(), "rig1") == 0);
  const seq::CcMod& back = r.lfo.mod(9);
  CHECK(back.source == seq::ModSource::Lfo);
  CHECK_EQ(back.cc, 43);
  CHECK_EQ(back.channel, 2);
  CHECK_EQ(back.low, 100);
  CHECK_EQ(back.high, 20);
  CHECK_EQ(back.lfo.periodTicks, 768);
  CHECK_EQ(r.project.bpmHundredths, 9700u);
  CHECK_EQ(r.lfo.settings().inputChannel, 4);
  CHECK(r.lfo.settings().sendClock);
  CHECK_EQ(r.lfo.profile(9), 1);
  // The working copy and settings save it, so it's there after a restart.
  CHECK(r.lfo.takeDirty());
  CHECK(r.lfo.takeSettingsDirty());
  CHECK(r.lfo.playing());
  CHECK_EQ(r.fake.depth, 0);
}

TEST(lfo_project_without_a_card) {
  LfoRig& r = *freshLfo();
  r.fake.sdCard = false;
  r.lfo.mod(2).source = seq::ModSource::Lfo;
  CHECK(!r.lfo.saveSd("rig"));
  CHECK(!r.lfo.loadSd("rig"));
  r.keys("fn+5 down enter");
  CHECK_EQ(r.app.stackDepth(), 1);  // the list, saying there's no card
  r.keys("enter");
  CHECK_EQ(r.app.stackDepth(), 1);
  CHECK(r.lfo.mod(2).source == seq::ModSource::Lfo);
}

TEST(lfo_project_bad_file_changes_nothing) {
  LfoRig& r = *freshLfo();
  CHECK(r.lfo.saveSd("empty"));
  const std::vector<uint8_t> good = r.fake.sdFiles["empty"];
  r.lfo.mod(3).source = seq::ModSource::Envelope;
  r.lfo.setInputChannel(6);
  // Cut short anywhere, or with something after the end.
  for (size_t n = 0; n < good.size(); n += 7) {
    r.fake.sdFiles["bad"].assign(good.begin(), good.begin() + static_cast<long>(n));
    CHECK(!r.lfo.loadSd("bad"));
  }
  r.fake.sdFiles["bad"] = good;
  r.fake.sdFiles["bad"].push_back(0);
  CHECK(!r.lfo.loadSd("bad"));
  r.fake.sdFiles["bad"] = good;
  r.fake.sdFiles["bad"][5] = 16;  // no such channel
  CHECK(!r.lfo.loadSd("bad"));
  // The Sequencer's kind of project.
  std::vector<uint8_t>& mud = r.fake.sdFiles["bad"];
  mud.resize(static_cast<size_t>(seq::encodeProject(r.project, nullptr, 0)));
  seq::encodeProject(r.project, mud.data(), static_cast<int>(mud.size()));
  CHECK(!r.lfo.loadSd("bad"));
  CHECK(r.lfo.mod(3).source == seq::ModSource::Envelope);
  CHECK_EQ(r.lfo.settings().inputChannel, 6);
  CHECK(r.lfo.playing());
  CHECK(std::strcmp(r.lfo.sdName(), "empty") == 0);
}

TEST(lfo_project_open_and_the_clock) {
  LfoRig& r = *freshLfo();
  CHECK(r.lfo.saveSd("internal"));
  r.lfo.setExternalClock(true);
  CHECK(r.lfo.saveSd("external"));
  // Stopped, waiting for Start: it still waits.
  CHECK(r.lfo.loadSd("external"));
  CHECK(!r.lfo.playing());
  // Already following a clock: it carries on.
  r.lfo.input(midi::Event::realtime(midi::kStart));
  CHECK(r.lfo.loadSd("external"));
  CHECK(r.lfo.playing());
  // The internal clock starts by itself, and an external one doesn't take that over.
  r.lfo.input(midi::Event::realtime(midi::kStop));
  CHECK(r.lfo.loadSd("internal"));
  CHECK(r.lfo.playing());
  CHECK(r.lfo.loadSd("external"));
  CHECK(!r.lfo.playing());
}

TEST(lfo_project_open_starts_the_slots_afresh) {
  LfoRig& r = *freshLfo();
  seq::CcMod& m = r.lfo.mod(0);
  m.source = seq::ModSource::Motion;
  m.motion.axis = seq::MotionAxis::Shake;
  m.cc = 20;
  m.channel = 0;
  CHECK(r.lfo.saveSd("shake"));
  r.sequencer.setMotion(0.0f, 0.0f, 1.0f, 0);
  r.ticks(4);
  CHECK_EQ(r.ccCount(0, 20), 1);
  r.lfo.sample();
  // The board hasn't moved, but the gear may have: the value goes out again.
  CHECK(r.lfo.loadSd("shake"));
  CHECK_EQ(r.lfo.history(0, 0), -1);
  r.ticks(4);
  CHECK_EQ(r.ccCount(0, 20), 2);
}

TEST(lfo_slots_page_m_turns_a_slot_off_and_back_on) {
  LfoRig& r = *freshLfo();
  seq::CcMod& m = r.lfo.mod(0);
  m.source = seq::ModSource::Envelope;
  m.cc = 43;
  r.lfo.takeDirty();
  r.keys("m");
  CHECK(m.source == seq::ModSource::Off);
  CHECK(r.lfo.takeDirty());
  r.keys("m");
  CHECK(m.source == seq::ModSource::Envelope);
  CHECK_EQ(m.cc, 43);
  CHECK(r.lfo.takeDirty());
  // Each slot remembers its own, and one that was never on comes on as an LFO.
  r.keys("m down m");
  CHECK(m.source == seq::ModSource::Off);
  CHECK(r.lfo.mod(1).source == seq::ModSource::Lfo);
  r.keys("up m");
  CHECK(m.source == seq::ModSource::Envelope);
  // A reset forgets.
  r.keys("m");
  r.lfo.resetSlots();
  r.keys("m");
  CHECK(m.source == seq::ModSource::Lfo);
  CHECK_EQ(r.app.stackDepth(), 0);
  CHECK_EQ(r.fake.depth, 0);
}

TEST(lfo_slots_page_del_clears_a_slot) {
  LfoRig& r = *freshLfo();
  const seq::CcMod empty = r.lfo.mod(2);
  seq::CcMod& m = r.lfo.mod(2);
  m.source = seq::ModSource::Envelope;
  m.cc = 43;
  m.channel = 5;
  m.low = 100;
  r.lfo.setProfile(2, 1);
  r.lfo.mod(3).source = seq::ModSource::Lfo;
  r.lfo.takeDirty();
  r.lfo.takeSettingsDirty();
  r.keys("down down del");
  CHECK_EQ(r.app.stackDepth(), 1);  // asks first
  r.keys("back");
  CHECK(m.source == seq::ModSource::Envelope);
  CHECK(!r.lfo.takeDirty());
  r.keys("del y");
  CHECK(m.source == seq::ModSource::Off);
  CHECK_EQ(m.cc, empty.cc);
  CHECK_EQ(m.channel, empty.channel);
  CHECK_EQ(m.low, empty.low);
  CHECK_EQ(r.lfo.profile(2), 0);
  CHECK(r.lfo.mod(3).source == seq::ModSource::Lfo);  // the others stay
  CHECK(r.lfo.takeDirty());
  CHECK(r.lfo.takeSettingsDirty());
  r.keys("m");  // nothing of the envelope is left
  CHECK(m.source == seq::ModSource::Lfo);
  CHECK_EQ(r.fake.depth, 0);
}

// ---- Solo and polarity ----

TEST(lfo_slots_page_solo) {
  LfoRig& r = *freshLfo();
  r.lfo.mod(0).source = seq::ModSource::Lfo;
  r.lfo.mod(1).source = seq::ModSource::Lfo;
  r.lfo.mod(1).cc = 75;
  r.keys("down s");
  CHECK(r.lfo.mod(1).solo);
  CHECK(r.lfo.anySolo());
  CHECK(r.lfo.takeDirty());
  r.fake.sent.clear();
  r.ticks(48);
  bool slot0 = false, slot1 = false;
  for (const midi::Event& e : r.fake.sent) {
    if (e.type() != midi::kControlChange) continue;
    slot0 = slot0 || e.d1 == r.lfo.mod(0).cc;
    slot1 = slot1 || e.d1 == 75;
  }
  CHECK(!slot0);
  CHECK(slot1);
  r.keys("s");
  CHECK(!r.lfo.anySolo());
  // Clearing a slot forgets its solo.
  r.keys("s");
  r.lfo.clearSlot(1);
  CHECK(!r.lfo.anySolo());
}

TEST(lfo_edit_page_polarity) {
  LfoRig& r = *freshLfo();
  seq::CcMod& m = r.lfo.mod(0);
  m.source = seq::ModSource::Lfo;
  m.low = 20;
  m.high = 100;
  r.keys("fn+2 down down down down down inc");  // Polarity, after the CC
  CHECK(m.bipolar);
  CHECK_EQ(m.low, 60);
  CHECK_EQ(m.depth, 40);
  r.keys("down binc down bdec bdec bdec bdec bdec");  // Centre +10, Depth -50
  CHECK_EQ(m.low, 70);
  CHECK_EQ(m.depth, -10);
  r.keys("up up inc");
  CHECK(!m.bipolar);
  CHECK_EQ(m.low, 80);
  CHECK_EQ(m.high, 60);
  CHECK_EQ(r.fake.depth, 0);
}
