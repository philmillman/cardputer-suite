// Device charts (pencilresearch/midi CSVs), setups, and how LFO mode uses them. Run from
// host/, so the repo's own charts are at ../midi.
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../tools/fake_seq.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "seq/project.h"
#include "seq/project_io.h"
#include "seq/sequencer.h"
#include "test.h"
#include "ui/app.h"
#include "ui/csv.h"
#include "ui/device_map.h"
#include "ui/device_store.h"
#include "ui/lfo_mode.h"
#include "ui/lfo_screens.h"
#include "ui/profiles.h"
#include "ui/setups.h"

using namespace ui;

namespace {

constexpr const char* kRoot = "../midi";

struct Records {
  std::vector<std::vector<std::string>> rows;
  std::vector<int> lines;
};

bool collect(void* context, const char* const* fields, int count, int line) {
  auto& r = *static_cast<Records*>(context);
  r.rows.emplace_back(fields, fields + count);
  r.lines.push_back(line);
  return true;
}

int readAll(const char* text, Records& out) {
  return readCsv(text, static_cast<int>(std::strlen(text)), collect, &out);
}

// The repo's charts, loaded once.
FolderDeviceStore& store() {
  static FolderDeviceStore s;
  static bool scanned = false;
  if (!scanned) {
    s.scan(kRoot);
    scanned = true;
  }
  return s;
}

int deviceIndex(const char* name) {
  for (int i = 0; i < store().deviceCount(); ++i) {
    if (std::strcmp(store().deviceName(i), name) == 0) return i;
  }
  return -1;
}

std::unique_ptr<DeviceMap> chart(const char* name) {
  std::unique_ptr<DeviceMap> map(new DeviceMap);
  int line = 0;
  CHECK(store().readDevice(deviceIndex(name), *map, &line));
  CHECK_EQ(line, 0);
  return map;
}

int parseText(const char* text, const DeviceMap& map, SetupFile& out, int* line = nullptr) {
  return parseSetups(text, static_cast<int>(std::strlen(text)), map, out, line);
}

// The profiles the board would have in LFO mode: the built-ins, then every chart.
void loadDeviceProfiles() {
  profiles().clearLoaded();
  for (int i = 0; i < store().deviceCount(); ++i) profiles().addDevice(store().deviceName(i), i);
}

int profileFor(const char* name) {
  return profiles().profileForDevice(deviceIndex(name));
}

struct DeviceRig {
  seq::Project project;
  FakeSeq fake;
  seq::Sequencer sequencer{project, fake};
  LfoMode lfo{project, sequencer, fake};
  FakeSystem system;
  App app{system};
  LfoPickerScreen picker{lfo};
  LfoSlotsScreen slots{lfo, picker};
  LfoEditScreen edit{lfo, picker};
  uint32_t now = 1000;

  DeviceRig() {
    loadDeviceProfiles();
    lfo.setDeviceStore(&store());
    app.addPage(&slots);
    app.addPage(&edit);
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
  midi::Event cc(uint8_t channel, uint8_t number) {
    return midi::Event::cc(channel, number, 64);
  }
};

DeviceRig* freshRig() {
  static DeviceRig* rig = nullptr;
  delete rig;
  rig = new DeviceRig();
  return rig;
}

}  // namespace

// ---- CSV ----

TEST(csv_reads_quotes_commas_and_newlines) {
  Records r;
  const char text[] =
      "\xEF\xBB\xBF"
      "a,b,c\r\n"
      "1,\"two, with comma\",\"say \"\"hi\"\"\"\r\n"
      "\n"
      "x,\"line one\nline two\",\r\n"
      "last,,row";
  CHECK_EQ(readAll(text, r), 4);
  CHECK(r.rows[0][0] == "a");  // the byte order mark is skipped
  CHECK(r.rows[1][1] == "two, with comma");
  CHECK(r.rows[1][2] == "say \"hi\"");
  CHECK(r.rows[2][1] == "line one\nline two");
  CHECK_EQ(static_cast<int>(r.rows[2].size()), 3);
  CHECK(r.rows[2][2].empty());
  CHECK_EQ(r.lines[2], 4);  // after the blank line
  CHECK_EQ(r.lines[3], 6);  // the quoted newline took a line
  CHECK(r.rows[3][1].empty());
  CHECK(r.rows[3][2] == "row");
}

TEST(csv_unclosed_quote_is_an_error) {
  Records r;
  CHECK_EQ(readAll("a,b\n1,\"never closed\n", r), -1);
  CHECK_EQ(static_cast<int>(r.rows.size()), 1);  // the rows before it still came through
}

// ---- Charts ----

TEST(device_charts_in_repo_parse) {
  CHECK_EQ(store().deviceCount(), 17);
  for (int i = 0; i < store().deviceCount(); ++i) {
    std::unique_ptr<DeviceMap> map(new DeviceMap);
    int line = -1;
    const bool ok = store().readDevice(i, *map, &line);
    if (!ok || line != 0) std::printf("    %s: line %d\n", store().deviceName(i), line);
    CHECK(ok);
    CHECK_EQ(line, 0);
    CHECK(map->count() > 0);
  }
  CHECK_EQ(chart("Synthstrom Deluge")->count(), 128);
  CHECK_EQ(chart("Hologram Microcosm")->count(), 35);
  CHECK(std::strcmp(chart("Hologram Microcosm")->device(), "Hologram Microcosm") == 0);
  char error[64];
  CHECK_EQ(store().check(error, sizeof(error)), 0);
}

TEST(device_kinds_and_labels) {
  auto micro = chart("Hologram Microcosm");
  CHECK(micro->find(8)->kind == CcKind::Continuous);  // Cutoff
  CHECK(micro->find(7)->kind == CcKind::Stepped);     // Shape: four waves
  CHECK(micro->find(22)->kind == CcKind::Switch);     // On/Off
  CHECK(micro->find(34)->kind == CcKind::Action);     // Erase
  CHECK(std::strcmp(micro->label(*micro->find(20), 70), "Large hall") == 0);
  CHECK(micro->label(*micro->find(8), 70) == nullptr);
  CHECK(std::strcmp(micro->name(*micro->findByName("cutoff")), "Cutoff") == 0);
  CHECK(std::strcmp(micro->sectionName(micro->find(8)->section), "Filter") == 0);

  auto onward = chart("Chase Bliss Onward");
  CHECK(onward->find(61)->kind == CcKind::Switch);  // the Size dip
  CHECK(onward->find(14)->kind == CcKind::Continuous);
  // "Expression" holds "press", but not as a word.
  CHECK(chart("KORG volca keys")->find(11)->kind == CcKind::Continuous);
  // "Left tap subdivision" is a setting, not a tap.
  CHECK(chart("Chase Bliss Lost and Found")->find(53)->kind == CcKind::Stepped);
}

TEST(device_destructive_ccs_are_blocked) {
  struct Danger {
    const char* device;
    int cc;
  };
  const Danger kDangers[] = {
      {"Chase Bliss Bad Mood", 56},   {"Chase Bliss Bad Mood", 110},
      {"Chase Bliss Bad Mood", 111},  {"Chase Bliss Bad Mood", 93},
      {"Chase Bliss Bad Mood", 51},   {"Chase Bliss Brothers 82", 111},
      {"Chase Bliss Onward", 56},     {"Chase Bliss Onward", 111},
      {"Chase Bliss Lost and Found", 56}, {"Chase Bliss Lost and Found", 111},
      {"Hologram Microcosm", 34},     {"Hologram Microcosm", 46},
      {"Hologram Microcosm", 28},     {"Woovebox", 64},
      {"Woovebox", 81},               {"Woovebox", 82},
      {"Woovebox", 83},               {"Woovebox", 84},
      {"Woovebox", 85},               {"Woovebox", 96},
      {"Woovebox", 97},               {"Waldorf Streichfett", 120},
      {"Waldorf Streichfett", 122},   {"Waldorf Streichfett", 123},
      {"Fred's Lab Tooro", 121},
  };
  for (const Danger& d : kDangers) {
    auto map = chart(d.device);
    if (!map->blocks(static_cast<uint8_t>(d.cc))) std::printf("    %s CC %d\n", d.device, d.cc);
    CHECK(map->blocks(static_cast<uint8_t>(d.cc)));
  }
  // No chart offers a factory reset to the CC picker.
  for (int i = 0; i < store().deviceCount(); ++i) {
    std::unique_ptr<DeviceMap> map(new DeviceMap);
    store().readDevice(i, *map);
    for (int k = 0; k < map->count(); ++k) {
      const DeviceCc& e = map->at(k);
      if (std::strstr(map->name(e), "eset")) CHECK(e.kind == CcKind::Action);
    }
  }
}

TEST(device_next_cc_skips_actions) {
  auto mood = chart("Chase Bliss Bad Mood");
  CHECK_EQ(mood->nextCc(55, 1), 61);  // past reset, synth settings and exit
  CHECK_EQ(mood->nextCc(61, -1), 33);
  CHECK_EQ(mood->nextCc(14, -1), 1);
  CHECK_EQ(mood->nextCc(1, -1), 1);  // stays put at the end
  CHECK_EQ(mood->nextCc(50, 1), 61);  // 51-55 are global settings or stop ramping
}

// ---- Setups ----

TEST(setups_in_repo_parse) {
  for (int i = 0; i < store().deviceCount(); ++i) {
    std::unique_ptr<DeviceMap> map(new DeviceMap);
    std::unique_ptr<SetupFile> setups(new SetupFile);
    CHECK(store().readDevice(i, *map));
    int line = 0;
    const bool found = store().readSetups(i, *map, *setups, &line);
    if (!found || line) std::printf("    %s.txt: line %d\n", store().deviceName(i), line);
    CHECK(found);
    CHECK_EQ(line, 0);
    CHECK(setups->count >= 2);
    for (int s = 0; s < setups->count; ++s) {
      const Setup& setup = setups->setups[s];
      CHECK(setup.count >= 1);
      for (int k = 0; k < setup.count; ++k) CHECK(!map->blocks(setup.mods[k].cc));
    }
  }
}

TEST(setups_parse_and_snap) {
  auto micro = chart("Hologram Microcosm");
  std::unique_ptr<SetupFile> file(new SetupFile);
  int line = 0;
  const char text[] =
      "channel = 3\n"
      "setup = Two\n"
      "lfo: cc = Cutoff, shape = S&H, period = 3 bars, phase = 52, restart = yes\n"
      "env: cc = 12, trigger = legato, attack = 1/8T, decay = 0, sustain = 40, oneshot = yes\n"
      "setup = Bad lines\n"
      "lfo: cc = Erase\n"                  // an Action
      "lfo: cc = Nothing like it\n"        // not on the chart
      "lfo: cc = Mix, shape = wobbly\n"    // no such shape
      "lfo: cc = 99, low = 5, high = 6\n"  // a number off the chart is fine
      "setup = Empty\n";
  CHECK_EQ(parseText(text, *micro, *file, &line), 2);
  CHECK_EQ(line, 6);
  CHECK_EQ(file->channel, 2);
  const Setup& two = file->setups[0];
  CHECK(std::strcmp(two.name, "Two") == 0);
  CHECK_EQ(two.count, 2);
  CHECK(two.mods[0].source == seq::ModSource::Lfo);
  CHECK_EQ(two.mods[0].cc, 8);
  CHECK(two.mods[0].lfo.shape == seq::LfoShape::SampleHold);
  CHECK_EQ(two.mods[0].lfo.periodTicks, seq::kPpqn * 4 * 2);  // 3 bars snaps to 2
  CHECK_EQ(two.mods[0].lfo.phase, 50);
  CHECK(two.mods[0].lfo.retrigger);
  CHECK(two.mods[1].source == seq::ModSource::Envelope);
  CHECK(two.mods[1].env.trigger == seq::EnvTrigger::Legato);
  CHECK_EQ(two.mods[1].env.attackTicks, 24);  // 1/8T is 32 ticks; the nearest offered is 1/16
  CHECK_EQ(two.mods[1].env.decayTicks, 0);
  CHECK_EQ(two.mods[1].env.sustain, 40);
  CHECK(two.mods[1].env.oneShot);
  const Setup& bad = file->setups[1];
  CHECK_EQ(bad.count, 1);
  CHECK_EQ(bad.mods[0].cc, 99);
  CHECK_EQ(bad.mods[0].low, 5);
  CHECK_EQ(bad.mods[0].high, 6);
}

TEST(setups_take_the_charts_range) {
  auto mood = chart("Chase Bliss Bad Mood");
  std::unique_ptr<SetupFile> file(new SetupFile);
  CHECK_EQ(parseText("setup = a\nlfo: cc = Wet clock division\n", *mood, *file), 0);  // global
  CHECK_EQ(parseText("setup = a\nlfo: cc = Clock\n", *mood, *file), 1);
  CHECK_EQ(file->setups[0].mods[0].low, 0);
  CHECK_EQ(file->setups[0].mods[0].high, 127);
}

TEST(setups_apply_from_the_slot_and_clamp) {
  DeviceRig& r = *freshRig();
  auto micro = chart("Hologram Microcosm");
  std::unique_ptr<SetupFile> file(new SetupFile);
  parseText(
      "channel = 5\nsetup = Four\n"
      "lfo: cc = Cutoff\nlfo: cc = Mix\nlfo: cc = Time, channel = 9\nlfo: cc = Space\n",
      *micro, *file);
  const int profile = profileFor("Hologram Microcosm");
  CHECK_EQ(applySetup(file->setups[0], file->channel, r.lfo, 14, profile), 2);
  CHECK(r.lfo.mod(14).source == seq::ModSource::Lfo);
  CHECK_EQ(r.lfo.mod(14).cc, 8);
  CHECK_EQ(r.lfo.mod(14).channel, 4);
  CHECK_EQ(r.lfo.mod(15).cc, 9);
  CHECK_EQ(r.lfo.profile(15), profile);
  CHECK(std::strcmp(profiles().ccName(profile, 9), "Mix") == 0);  // learned for the slot list
  CHECK(r.lfo.mod(13).source == seq::ModSource::Off);
  CHECK_EQ(applySetup(file->setups[0], -1, r.lfo, 0, profile), 4);
  CHECK_EQ(r.lfo.mod(2).channel, 8);  // the line's own channel
  CHECK_EQ(r.lfo.mod(3).channel, 0);  // the slot's, with no channel in the file
}

// ---- LFO mode ----

TEST(lfo_device_slot_blocks_actions) {
  DeviceRig& r = *freshRig();
  const int mood = profileFor("Chase Bliss Bad Mood");
  CHECK(mood >= kBuiltInProfiles);
  r.lfo.mod(0).channel = 1;
  r.lfo.setProfile(0, mood);
  r.lfo.setCc(0, 56);  // factory reset
  CHECK(r.lfo.blocked(0));
  CHECK(!r.lfo.shouldSend(r.cc(1, 56)));
  CHECK(r.lfo.shouldSend(r.cc(2, 56)));  // another channel is someone else
  CHECK(r.lfo.shouldSend(r.cc(1, 14)));
  r.lfo.setCc(0, 14);
  CHECK(!r.lfo.blocked(0));
  CHECK(r.lfo.shouldSend(r.cc(1, 56)));
  // Back on plain MIDI out, nothing is known about CC 56.
  r.lfo.setCc(0, 56);
  r.lfo.setProfile(0, 0);
  CHECK(!r.lfo.blocked(0));
}

TEST(lfo_device_without_its_chart_blocks_everything) {
  DeviceRig& r = *freshRig();
  profiles().addDevice("Gone", 30);  // no such file
  r.lfo.setProfile(0, profiles().count() - 1);
  CHECK(r.lfo.blocked(0));
}

TEST(lfo_edit_cc_steps_through_the_chart) {
  DeviceRig& r = *freshRig();
  r.lfo.setProfile(0, profileFor("Chase Bliss Bad Mood"));
  r.lfo.setCc(0, 55);
  // Edit page: Slot, (Now), Source, Device, Channel, CC.
  r.keys("fn+2 down down down down inc");
  CHECK_EQ(r.lfo.mod(0).cc, 61);
  r.keys("dec");
  CHECK_EQ(r.lfo.mod(0).cc, 33);
  CHECK(!r.lfo.blocked(0));
}

TEST(lfo_cc_picker_lists_the_chart_without_actions) {
  DeviceRig& r = *freshRig();
  r.lfo.setProfile(0, profileFor("Hologram Microcosm"));
  r.lfo.setCc(0, 9);  // Mix
  r.lfo.mod(0).low = 90;
  r.lfo.mod(0).high = 10;  // inverted
  r.keys("fn+2 down down down down enter");
  CHECK(r.app.top() == &r.picker);
  // 35 CCs less 9 Actions, under 7 section headers: Preset is all Actions, so it's left out.
  CHECK_EQ(r.picker.itemCount(), 35 - 9 + 7);
  r.keys("up up");  // from Mix, past Resonance, to Cutoff: both in the Filter section
  r.keys("enter");
  CHECK(r.app.top() == &r.edit);
  CHECK_EQ(r.lfo.mod(0).cc, 8);
  CHECK_EQ(r.lfo.mod(0).low, 127);  // the chart's range, still inverted
  CHECK_EQ(r.lfo.mod(0).high, 0);
}

TEST(lfo_device_picker_sets_the_profile) {
  DeviceRig& r = *freshRig();
  r.keys("fn+2 down down enter");
  CHECK(r.app.top() == &r.picker);
  CHECK_EQ(r.picker.itemCount(), profiles().count());
  r.keys("down down enter");  // past MIDI out and Synth, to the first chart
  CHECK_EQ(r.lfo.profile(0), kBuiltInProfiles);
  CHECK(r.app.top() == &r.edit);
}

TEST(lfo_load_setup_from_the_slots_page) {
  DeviceRig& r = *freshRig();
  const int micro = profileFor("Hologram Microcosm");
  r.lfo.setSlot(2);
  r.lfo.setProfile(2, micro);
  r.keys("l");
  CHECK(r.app.top() == &r.picker);
  CHECK_EQ(r.picker.itemCount(), 4);
  r.keys("enter");  // "Slow filter swell", into slots 3 and 4, which are off
  CHECK(r.app.top() == &r.slots);
  CHECK(r.lfo.mod(2).source == seq::ModSource::Lfo);
  CHECK_EQ(r.lfo.mod(2).cc, 8);
  CHECK_EQ(r.lfo.mod(3).cc, 15);
  CHECK_EQ(r.lfo.profile(3), micro);

  // Again over slots in use asks first.
  r.keys("l down enter");
  CHECK(r.app.top() != &r.slots);
  r.keys("y");
  CHECK(r.app.top() == &r.slots);
  CHECK_EQ(r.lfo.mod(2).cc, 10);  // "Drifting time"
}

TEST(lfo_load_setup_picks_a_device_first) {
  DeviceRig& r = *freshRig();
  r.keys("l");
  CHECK(r.app.top() == &r.picker);
  CHECK_EQ(r.picker.itemCount(), 17);
  r.keys("enter");  // the first chart, Arturia MicroFreak
  CHECK_EQ(r.picker.itemCount(), 3);
  r.keys("enter");
  CHECK(r.app.top() == &r.slots);
  CHECK_EQ(r.lfo.profile(0), profileFor("Arturia MicroFreak"));
  CHECK_EQ(r.lfo.mod(0).cc, 12);  // Timbre
}

TEST(lfo_settings_find_devices_by_name) {
  DeviceRig& r = *freshRig();
  const int mood = profileFor("Chase Bliss Bad Mood");
  r.lfo.setProfile(5, mood);
  uint8_t blob[LfoMode::kSettingsBlobSize];
  CHECK_EQ(r.lfo.encodeSettings(blob, sizeof(blob)), LfoMode::kSettingsBlobSize);

  // A new text profile pushes every chart one place down.
  profiles().clearLoaded();
  Profile extra;
  std::snprintf(extra.name, sizeof(extra.name), "Added later");
  profiles().add(extra);
  for (int i = 0; i < store().deviceCount(); ++i) profiles().addDevice(store().deviceName(i), i);
  CHECK_EQ(profileFor("Chase Bliss Bad Mood"), mood + 1);
  CHECK(r.lfo.decodeSettings(blob, sizeof(blob)));
  CHECK_EQ(r.lfo.profile(5), mood + 1);
  CHECK_EQ(r.lfo.profile(4), 0);

  // Version 1 kept indexes.
  uint8_t v1[5 + kLfoSlots] = {'F', 1, 0xFF, 0, 0};
  v1[5 + 3] = 1;
  CHECK(r.lfo.decodeSettings(v1, sizeof(v1)));
  CHECK_EQ(r.lfo.profile(3), 1);
  profiles().clearLoaded();
}

// ---- LFO projects and devices ----

namespace {

// The repo's charts, checking as each one is read that nothing can be sent yet: the board's
// sequencer task keeps running while a project opens.
class WatchedStore : public DeviceStore {
 public:
  LfoMode* lfo = nullptr;
  int reads = 0;
  int leaks = 0;
  int deviceCount() const override { return store().deviceCount(); }
  const char* deviceName(int index) const override { return store().deviceName(index); }
  bool readDevice(int index, DeviceMap& out, int* errorLine) override {
    ++reads;
    if (lfo && lfo->shouldSend(midi::Event::cc(1, 56, 64))) ++leaks;
    return store().readDevice(index, out, errorLine);
  }
  bool readSetups(int index, const DeviceMap& device, SetupFile& out, int* errorLine) override {
    return store().readSetups(index, device, out, errorLine);
  }
};

}  // namespace

TEST(lfo_project_opening_never_sends_a_blocked_cc) {
  DeviceRig& r = *freshRig();
  WatchedStore watched;
  r.lfo.setDeviceStore(&watched);
  // CC 56 is a factory reset on a Bad Mood. Motion sends while stopped too.
  r.lfo.setProfile(0, profileFor("Hologram Microcosm"));
  r.lfo.setProfile(1, profileFor("Chase Bliss Bad Mood"));
  r.lfo.mod(1).source = seq::ModSource::Motion;
  r.lfo.mod(1).channel = 1;
  r.lfo.setCc(1, 56);
  CHECK(r.lfo.blocked(1));
  CHECK(r.lfo.saveSd("risky"));
  r.lfo.resetSlots();
  CHECK(r.lfo.shouldSend(midi::Event::cc(1, 56, 64)));

  watched.lfo = &r.lfo;
  watched.reads = 0;
  CHECK(r.lfo.loadSd("risky"));
  CHECK(watched.reads > 0);
  CHECK_EQ(watched.leaks, 0);
  CHECK(r.lfo.blocked(1));
  CHECK(!r.lfo.blocked(2));
  CHECK_EQ(r.lfo.profile(1), profileFor("Chase Bliss Bad Mood"));
  char note[48];
  CHECK(!r.lfo.openedNote(note, sizeof(note)));
  r.lfo.setDeviceStore(&store());
  profiles().clearLoaded();
}

TEST(lfo_project_without_its_charts) {
  DeviceRig& r = *freshRig();
  const int mood = profileFor("Chase Bliss Bad Mood");
  for (int s = 0; s < 3; ++s) {
    r.lfo.setProfile(s, mood);
    r.lfo.mod(s).channel = 1;
  }
  r.lfo.mod(0).source = seq::ModSource::Lfo;
  r.lfo.setCc(0, 56);
  r.lfo.mod(1).source = seq::ModSource::Lfo;
  r.lfo.setCc(1, 14);
  r.lfo.setCc(2, 15);  // left Off
  CHECK(r.lfo.blocked(0));
  CHECK(!r.lfo.blocked(1));
  CHECK(r.lfo.saveSd("pedal"));

  // A board whose card has no charts.
  profiles().clearLoaded();
  CHECK(r.lfo.loadSd("pedal"));
  CHECK(r.lfo.mod(0).source == seq::ModSource::Off);  // nothing here knows to block it
  CHECK_EQ(r.lfo.mod(0).cc, 56);
  r.lfo.mod(0).source = seq::ModSource::Lfo;  // turned back on, it still can't send
  CHECK(!r.lfo.shouldSend(r.cc(1, 56)));
  CHECK(r.lfo.mod(1).source == seq::ModSource::Lfo);
  CHECK(r.lfo.shouldSend(r.cc(1, 14)));
  CHECK_EQ(r.lfo.profile(1), 0);
  char note[48];
  CHECK(r.lfo.openedNote(note, sizeof(note)));
  CHECK(std::strcmp(note, "Opened. 2 slots' devices not found") == 0);
}

namespace {

// A slot on a Bad Mood's factory reset, moved by the board, and one on a CC that's fine.
void setUpRisky(DeviceRig& r) {
  for (int s = 0; s < 2; ++s) {
    r.lfo.setProfile(s, profileFor("Chase Bliss Bad Mood"));
    r.lfo.mod(s).source = seq::ModSource::Motion;
    r.lfo.mod(s).channel = 1;
  }
  r.lfo.setCc(0, 56);
  r.lfo.setCc(1, 14);
}

}  // namespace

TEST(lfo_start_never_sends_a_blocked_cc) {
  DeviceRig& r = *freshRig();
  setUpRisky(r);
  CHECK(r.lfo.saveWorking());
  r.lfo.resetSlots();
  uint8_t blob[LfoMode::kSettingsBlobSize];
  r.lfo.setProfile(0, profileFor("Chase Bliss Bad Mood"));
  r.lfo.setProfile(1, profileFor("Chase Bliss Bad Mood"));
  r.lfo.encodeSettings(blob, sizeof(blob));

  // A start: nothing known about the slots yet.
  seq::Sequencer sequencer{r.project, r.fake};
  LfoMode lfo{r.project, sequencer, r.fake};
  WatchedStore watched;
  watched.lfo = &lfo;
  lfo.setDeviceStore(&watched);
  CHECK(lfo.decodeSettings(blob, sizeof(blob)));
  lfo.begin();
  CHECK(watched.reads > 0);
  CHECK_EQ(watched.leaks, 0);
  CHECK(lfo.blocked(0));
  CHECK(!lfo.blocked(1));
  CHECK(!lfo.takeDirty());
  profiles().clearLoaded();
}

TEST(lfo_start_without_the_card_keeps_blocked_slots_blocked) {
  DeviceRig& r = *freshRig();
  setUpRisky(r);
  uint8_t blob[LfoMode::kSettingsBlobSize];
  r.lfo.encodeSettings(blob, sizeof(blob));
  CHECK(r.lfo.saveWorking());

  profiles().clearLoaded();
  CHECK(r.lfo.decodeSettings(blob, sizeof(blob)));
  r.lfo.begin();
  CHECK(r.lfo.blocked(0));
  CHECK(!r.lfo.shouldSend(r.cc(1, 56)));
  CHECK(!r.lfo.blocked(1));
  CHECK(r.lfo.mod(0).source == seq::ModSource::Motion);  // it's there when the card is back
  // Saving now doesn't forget it.
  CHECK(r.lfo.saveWorking());
  r.lfo.begin();
  CHECK(r.lfo.blocked(0));

  // With the card back, the chart decides again.
  const std::vector<uint8_t> working = r.fake.files[0];
  loadDeviceProfiles();
  CHECK(r.lfo.decodeSettings(blob, sizeof(blob)));
  r.lfo.begin();
  CHECK(r.lfo.blocked(0));
  r.lfo.setCc(0, 14);
  CHECK(!r.lfo.blocked(0));

  // Without it, choosing another CC is the player's own choice.
  profiles().clearLoaded();
  CHECK(r.lfo.decodeSettings(blob, sizeof(blob)));
  r.fake.files[0] = working;
  r.lfo.begin();
  CHECK(r.lfo.blocked(0));
  r.lfo.setCc(0, 56);  // no change
  CHECK(r.lfo.blocked(0));
  r.lfo.setCc(0, 20);
  CHECK(!r.lfo.blocked(0));
}

TEST(lfo_start_from_an_older_working_copy) {
  DeviceRig& r = *freshRig();
  setUpRisky(r);
  uint8_t blob[LfoMode::kSettingsBlobSize];
  r.lfo.encodeSettings(blob, sizeof(blob));
  // Up to 0.3.0 it was the slots alone.
  std::vector<uint8_t>& file = r.fake.files[0];
  file.resize(static_cast<size_t>(seq::encodeProject(r.project, nullptr, 0)));
  seq::encodeProject(r.project, file.data(), static_cast<int>(file.size()));

  CHECK(r.lfo.decodeSettings(blob, sizeof(blob)));
  r.lfo.begin();
  CHECK_EQ(r.lfo.mod(0).cc, 56);
  CHECK(r.lfo.blocked(0));
  CHECK(!r.lfo.blocked(1));
  CHECK(r.lfo.takeDirty());  // saved again in the new format

  // With no card either, nothing says which were blocked, so both are.
  profiles().clearLoaded();
  CHECK(r.lfo.decodeSettings(blob, sizeof(blob)));
  r.lfo.begin();
  CHECK(r.lfo.blocked(0));
  CHECK(r.lfo.blocked(1));
  CHECK(!r.lfo.blocked(2));
}
