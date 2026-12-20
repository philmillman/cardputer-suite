#include <cstdio>
#include <cstring>
#include <vector>

#include "seq/project.h"
#include "seq/project_io.h"
#include "seq/recorder.h"
#include "synth/params.h"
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

namespace {

// Turns a version 5 file with no custom sounds into an older version: version 4 has no
// swing byte after the custom-effects byte, no polarity and solo bytes at the end of each
// modulator, nor a solo byte at the end of each track; version 3 also has no motion axis at
// the end of each modulator; version 2 has no custom-effects byte after the clock, nor a
// custom-sound byte at the end of each track; version 1 also lacks each track's three synth
// bytes before that.
std::vector<uint8_t> downgrade(std::vector<uint8_t> bytes, const Project& p, int version) {
  constexpr int kFxCustomAt = 11;
  const int tracksAt = kFxCustomAt + 1 + 1 + 2 * p.chainLength + kPatterns * (2 + kTracks);
  // After the tracks: a 2-byte step count, and the steps.
  int stepBytes = 2;
  for (int i = 0; i < p.steps.size(); ++i) {
    uint8_t pattern, track, index;
    stepBytes += 8 + p.steps.at(i, pattern, track, index).count;
  }
  // Version 5's extras, from the end backwards so the offsets before them hold.
  {
    constexpr int kModsAt = 19;
    constexpr int kModV5 = 22;
    const int tracksV5At = tracksAt + 1;
    const int trackV5 = (static_cast<int>(bytes.size()) - tracksV5At - stepBytes) / kTracks;
    CHECK_EQ(trackV5, 112);
    for (int t = kTracks - 1; t >= 0; --t) {
      const int track = tracksV5At + t * trackV5;
      bytes.erase(bytes.begin() + track + trackV5 - 1);
      for (int m = kCcMods - 1; m >= 0; --m) {
        const auto mod = bytes.begin() + track + kModsAt + m * kModV5;
        bytes.erase(mod + kModV5 - 2, mod + kModV5);
      }
    }
    bytes.erase(bytes.begin() + kFxCustomAt + 1);
  }
  bytes[4] = static_cast<uint8_t>(version);
  if (version == 4) return bytes;
  // A track: 19 bytes, then 4 modulators of 20, then 4 more.
  constexpr int kModsAt = 19;
  constexpr int kModV4 = 20;
  const int trackV4 = (static_cast<int>(bytes.size()) - tracksAt - stepBytes) / kTracks;
  CHECK_EQ(trackV4, 103);
  for (int t = kTracks - 1; t >= 0; --t) {
    for (int m = kCcMods - 1; m >= 0; --m) {
      bytes.erase(bytes.begin() + tracksAt + t * trackV4 + kModsAt + m * kModV4 + kModV4 - 1);
    }
  }
  bytes[4] = static_cast<uint8_t>(version);
  if (version == 3) return bytes;
  const int trackV3 = trackV4 - kCcMods;
  const int strip = version == 1 ? 4 : 1;
  for (int t = kTracks - 1; t >= 0; --t) {
    const auto end = bytes.begin() + tracksAt + t * trackV3 + trackV3;
    bytes.erase(end - strip, end);
  }
  bytes.erase(bytes.begin() + kFxCustomAt);
  bytes[4] = static_cast<uint8_t>(version);
  return bytes;
}

}  // namespace

TEST(project_io_reads_version_1) {
  static Project a;
  static Project b;
  a = Project();
  a.internalPreset = 9;
  a.tracks[3].channel = 5;
  a.tracks[3].synthPreset = 2;  // not in a version 1 file
  a.tracks[3].fx.curveAmount = 77;
  a.toggleNote(0, 3, 4, 62);
  const std::vector<uint8_t> bytes = downgrade(encode(a), a, 1);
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
    CHECK(!t.synthCustom);
  }
}

TEST(project_io_reads_version_3) {
  static Project a;
  static Project b;
  a = Project();
  a.tracks[1].mods[2].source = ModSource::Lfo;
  a.tracks[1].mods[2].cc = 74;
  a.tracks[1].mods[2].env.releaseTicks = 33;
  const std::vector<uint8_t> bytes = downgrade(encode(a), a, 3);
  b = Project();
  b.tracks[1].mods[2].motion.axis = MotionAxis::Shake;  // nothing left behind
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
  CHECK(b.tracks[1].mods[2].source == ModSource::Lfo);
  CHECK_EQ(b.tracks[1].mods[2].cc, 74);
  CHECK_EQ(b.tracks[1].mods[2].env.releaseTicks, 33);
  CHECK(b.tracks[1].mods[2].motion.axis == MotionAxis::TiltX);
}

TEST(project_io_version_3_has_no_motion) {
  // A version 3 file can't say Motion or Shake.
  static Project a;
  a = Project();
  a.tracks[0].mods[0].source = ModSource::Motion;
  std::vector<uint8_t> bytes = downgrade(encode(a), a, 3);
  static Project b;
  CHECK(!decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
}

TEST(project_io_keeps_motion_and_track_modulation) {
  static Project a;
  static Project b;
  a = Project();
  CcMod& m = a.tracks[6].mods[1];
  m.source = ModSource::Motion;
  m.motion.axis = MotionAxis::TiltY;
  a.tracks[6].mods[3].source = ModSource::Envelope;
  a.tracks[6].mods[3].env.trigger = EnvTrigger::Shake;
  Track& t = a.tracks[2];
  t.synthCustom = true;
  std::snprintf(t.synthName, sizeof(t.synthName), "Tilted");
  t.synthMod.route[0] = {synth::ModSource::TiltX, synth::ModTarget::Cutoff, -0.75f};
  t.synthMod.lfo[1].rateHz = 6.5f;
  const std::vector<uint8_t> bytes = encode(a);
  b = Project();
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
  CHECK(b.tracks[6].mods[1].source == ModSource::Motion);
  CHECK(b.tracks[6].mods[1].motion.axis == MotionAxis::TiltY);
  CHECK(b.tracks[6].mods[3].env.trigger == EnvTrigger::Shake);
  CHECK(b.tracks[2].synthCustom);
  CHECK(synth::sameMod(b.tracks[2].synthMod, t.synthMod));
}

TEST(project_io_reads_version_2) {
  static Project a;
  static Project b;
  a = Project();
  a.internalPreset = 4;
  a.tracks[2].synthPreset = 12;
  a.tracks[2].synthLevel = 40;
  a.toggleNote(1, 2, 3, 50);
  a.toggleNote(1, 2, 3, 57);
  const std::vector<uint8_t> bytes = downgrade(encode(a), a, 2);
  b = Project();
  b.fxCustom = true;  // a project loaded before doesn't leave its effects behind
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
  CHECK_EQ(b.internalPreset, 4);
  CHECK(!b.fxCustom);
  CHECK_EQ(b.tracks[2].synthPreset, 12);
  CHECK_EQ(b.tracks[2].synthLevel, 40);
  CHECK(!b.tracks[2].synthCustom);
  CHECK(b.steps.find(1, 2, 3) != nullptr);
}

TEST(project_io_keeps_custom_sounds) {
  static Project a;
  static Project b;
  a = Project();
  Track& t = a.tracks[5];
  t.synthCustom = true;
  std::snprintf(t.synthName, sizeof(t.synthName), "My Bass");
  t.synthPatch = synth::factoryPreset(9).patches[0];
  t.synthPatch.cutoffHz = 777.0f;
  t.synthPatch.engine = synth::Engine::Fm;
  a.fxCustom = true;
  std::snprintf(a.fxName, sizeof(a.fxName), "Big Room");
  a.fx.reverbMix = 0.66f;
  a.fx.delaySeconds = 0.5f;
  const std::vector<uint8_t> bytes = encode(a);
  b = Project();
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
  CHECK(b.tracks[5].synthCustom);
  CHECK(std::strcmp(b.tracks[5].synthName, "My Bass") == 0);
  CHECK(synth::samePatch(b.tracks[5].synthPatch, t.synthPatch));
  CHECK(!b.tracks[4].synthCustom);
  CHECK(b.fxCustom);
  CHECK(std::strcmp(b.fxName, "Big Room") == 0);
  CHECK(synth::sameFx(b.fx, a.fx));
  // Cut short inside the patch, it's refused.
  CHECK(!decodeProject(bytes.data(), static_cast<int>(bytes.size()) - 40, nullptr));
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

TEST(project_io_keeps_swing_solo_and_polarity) {
  static Project a;
  static Project b;
  a = Project();
  a.swing = 66;
  a.tracks[4].solo = true;
  CcMod& m = a.tracks[1].mods[3];
  m.source = ModSource::Lfo;
  m.bipolar = true;
  m.low = 70;
  m.depth = -25;
  m.solo = true;
  const std::vector<uint8_t> bytes = encode(a);
  b = Project();
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), &b));
  CHECK_EQ(b.swing, 66);
  CHECK(b.tracks[4].solo);
  CHECK(!b.tracks[3].solo);
  const CcMod& n = b.tracks[1].mods[3];
  CHECK(n.bipolar);
  CHECK(n.solo);
  CHECK_EQ(n.low, 70);
  CHECK_EQ(n.depth, -25);
  CHECK(!b.tracks[1].mods[2].bipolar);
  // An older file is straight, with nothing soloed.
  a.swing = 75;
  const std::vector<uint8_t> v4 = downgrade(encode(a), a, 4);
  b = Project();
  b.swing = 60;
  CHECK(decodeProject(v4.data(), static_cast<int>(v4.size()), &b));
  CHECK_EQ(b.swing, 50);
  CHECK(!b.tracks[4].solo);
  CHECK(!b.tracks[1].mods[3].bipolar);
  // Swing outside 50 to 75 isn't a project.
  std::vector<uint8_t> bad = encode(a);
  bad[12] = 80;
  CHECK(!decodeProject(bad.data(), static_cast<int>(bad.size()), nullptr));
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
