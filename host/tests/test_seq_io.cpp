#include <vector>

#include "seq/project.h"
#include "seq/project_io.h"
#include "seq/recorder.h"
#include "test.h"

using namespace seq;

namespace {

std::vector<uint8_t> encode(const Project& p) {
  std::vector<uint8_t> out(static_cast<size_t>(encodeProject(p, nullptr, 0)));
  encodeProject(p, out.data(), static_cast<int>(out.size()));
  return out;
}

}  // namespace

// ---- Project files ----

TEST(project_io_reads_version_1) {
  // A version 1 file is version 2 without each track's three synth bytes at its end.
  static Project a;
  static Project b;
  a = Project();
  a.internalPreset = 9;
  a.tracks[3].channel = 5;
  a.tracks[3].synthPreset = 2;  // not in a version 1 file
  a.tracks[3].fx.curveAmount = 77;
  a.toggleNote(0, 3, 4, 62);
  std::vector<uint8_t> bytes = encode(a);
  bytes[4] = 1;
  const int tracksAt = 11 + 1 + 2 * a.chainLength + kPatterns * (2 + kTracks);
  // After the tracks: a 2-byte step count and the one step, 9 bytes for a single note.
  const int kTrackV2 = (static_cast<int>(bytes.size()) - tracksAt - 2 - 9) / kTracks;
  CHECK_EQ(kTrackV2, 98);
  if (kTrackV2 != 98) return;
  for (int t = kTracks - 1; t >= 0; --t) {
    const auto end = bytes.begin() + tracksAt + t * kTrackV2 + kTrackV2;
    bytes.erase(end - 3, end);
  }
  b = Project();
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
  CHECK_EQ(b.internalPreset, 9);
  CHECK_EQ(b.tracks[3].channel, 5);
  CHECK_EQ(b.tracks[3].fx.curveAmount, 77);
  CHECK(b.steps.find(0, 3, 4) != nullptr);
  // Every track takes the project's one preset, as version 1 played it.
  for (const Track& t : b.tracks) {
    CHECK_EQ(t.synthPreset, 9);
    CHECK_EQ(t.synthVoices, kMaxSynthVoices);
    CHECK_EQ(t.synthLevel, 100);
  }
}

TEST(project_io_rejects_bad_synth_fields) {
  static Project a;
  a = Project();
  a.tracks[0].synthVoices = 0;
  std::vector<uint8_t> bytes = encode(a);
  CHECK(!decodeProject(bytes.data(), static_cast<int>(bytes.size()), nullptr));
  a.tracks[0].synthVoices = 3;
  a.tracks[0].synthLevel = 101;
  bytes = encode(a);
  CHECK(!decodeProject(bytes.data(), static_cast<int>(bytes.size()), nullptr));
}

TEST(project_io_round_trip) {
  static Project a;
  static Project b;
  a = Project();
  a.bpmHundredths = 9350;
  a.internalPreset = 7;
  a.chainLength = 2;
  a.chain[0] = {3, 2};
  a.chain[1] = {5, 1};
  a.lengths[3][2] = 12;
  a.patternTicks[3] = kPpqn * 3;
  Track& t = a.tracks[2];
  t.channel = 9;
  t.profile = 1;
  t.muted = true;
  t.stepTicks = 12;
  t.arp = {ArpMode::UpDown, 12, 3, 60};
  t.fx.transpose = -5;
  t.fx.chord = ChordGen::Minor7;
  t.fx.scale = Scale::Dorian;
  t.fx.scaleRoot = 2;
  t.fx.echoRepeats = 3;
  t.mods[1].source = ModSource::Envelope;
  t.mods[1].cc = 74;
  t.mods[1].channel = 4;
  t.mods[1].env.releaseTicks = 300;
  t.synthPreset = 11;
  t.synthVoices = 2;
  t.synthLevel = 70;
  a.toggleNote(3, 2, 0, 60);
  a.toggleNote(3, 2, 0, 64);
  a.toggleNote(15, 7, 63, 127);
  a.steps.find(3, 2, 0)->ratchet = 3;
  a.steps.find(3, 2, 0)->gate = 140;

  const std::vector<uint8_t> bytes = encode(a);
  CHECK(bytes.size() < 2000u);
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), nullptr));
  b = Project();
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
  CHECK_EQ(b.bpmHundredths, 9350);
  CHECK_EQ(b.internalPreset, 7);
  CHECK_EQ(b.chainLength, 2);
  CHECK_EQ(b.chain[1].pattern, 5);
  CHECK_EQ(b.lengths[3][2], 12);
  CHECK_EQ(b.patternTicks[3], kPpqn * 3);
  CHECK_EQ(b.tracks[2].channel, 9);
  CHECK_EQ(b.tracks[2].profile, 1);
  CHECK(b.tracks[2].muted);
  CHECK_EQ(b.tracks[2].synthPreset, 11);
  CHECK_EQ(b.tracks[2].synthVoices, 2);
  CHECK_EQ(b.tracks[2].synthLevel, 70);
  CHECK(b.tracks[2].arp.mode == ArpMode::UpDown);
  CHECK_EQ(b.tracks[2].fx.transpose, -5);
  CHECK(b.tracks[2].fx.scale == Scale::Dorian);
  CHECK(b.tracks[2].mods[1].source == ModSource::Envelope);
  CHECK_EQ(b.tracks[2].mods[1].channel, 4);
  CHECK_EQ(b.tracks[2].mods[1].env.releaseTicks, 300);
  CHECK_EQ(b.steps.size(), 2);
  const Step* s = b.steps.find(3, 2, 0);
  CHECK(s != nullptr);
  CHECK_EQ(s->count, 2);
  CHECK_EQ(s->notes[1], 64);
  CHECK_EQ(s->ratchet, 3);
  CHECK_EQ(s->gate, 140);
  CHECK(b.steps.find(15, 7, 63) != nullptr);
  CHECK(encode(b) == bytes);
}

TEST(project_io_bad_file_leaves_project_alone) {
  static Project a;
  static Project b;
  a = Project();
  a.toggleNote(0, 0, 0, 60);
  std::vector<uint8_t> bytes = encode(a);
  b = Project();
  b.toggleNote(1, 1, 1, 50);

  std::vector<uint8_t> truncated(bytes.begin(), bytes.end() - 3);
  CHECK(!decodeProject(truncated.data(), static_cast<int>(truncated.size()), &b));
  std::vector<uint8_t> badStep = bytes;
  badStep[badStep.size() - 6] = 200;  // a note above 127
  CHECK(!decodeProject(badStep.data(), static_cast<int>(badStep.size()), &b));
  std::vector<uint8_t> badMagic = bytes;
  badMagic[0] = 'X';
  CHECK(!decodeProject(badMagic.data(), static_cast<int>(badMagic.size()), &b));
  CHECK(b.steps.find(1, 1, 1) != nullptr);
  CHECK(b.steps.find(0, 0, 0) == nullptr);
}

TEST(project_io_empty_project_is_small) {
  static Project a;
  a = Project();
  CHECK(encodeProject(a, nullptr, 0) < 1200);
}

TEST(project_add_note_does_not_toggle) {
  static Project p;
  p = Project();
  CHECK(p.addNote(0, 0, 4, 60));
  CHECK(p.addNote(0, 0, 4, 60));
  CHECK_EQ(p.steps.find(0, 0, 4)->count, 1);
  CHECK(p.addNote(0, 0, 4, 64));
  CHECK_EQ(p.steps.find(0, 0, 4)->count, 2);
}

// ---- Recorder ----

TEST(recorder_quantizes_to_nearest_step) {
  static Project p;
  p = Project();  // 16 steps of 24 ticks
  CHECK_EQ(Recorder::stepFor(p, 0, 0, 0), 0);
  CHECK_EQ(Recorder::stepFor(p, 0, 0, 11), 0);
  CHECK_EQ(Recorder::stepFor(p, 0, 0, 12), 1);
  CHECK_EQ(Recorder::stepFor(p, 0, 0, 24 * 15 + 13), 0);  // wraps to the start
  CHECK_EQ(Recorder::stepFor(p, 0, 0, 24 * 16 + 30), 1);  // on the second pass
}

TEST(recorder_writes_notes_and_gate) {
  static Project p;
  p = Project();
  Recorder r;
  r.noteOn(p, 0, 1, 48, 60, 90);
  r.noteOn(p, 0, 1, 50, 64, 110);
  r.noteOff(p, 60, 48 + 12);
  const Step* s = p.steps.find(0, 1, 2);
  CHECK(s != nullptr);
  CHECK_EQ(s->count, 2);
  CHECK_EQ(s->velocity, 110);
  CHECK_EQ(s->gate, 50);
  r.noteOff(p, 64, 50 + 240);  // held far too long: capped
  CHECK_EQ(s->gate, Recorder::kMaxGate);
  r.noteOn(p, 0, 1, 96, 67, 80);
  r.noteOff(p, 67, 97);  // a tap
  CHECK_EQ(p.steps.find(0, 1, 4)->gate, Recorder::kMinGate);
}
