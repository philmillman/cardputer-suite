// Sistra Cardputer's project, its file and the player: where every hit lands.
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "sistra/engine.h"
#include "sistra/player.h"
#include "sistra/project.h"
#include "sistra/project_io.h"
#include "test.h"

using namespace sistra;

namespace {

// A short block of DC: its onset is easy to find in the output.
std::vector<int16_t>& clickData() {
  static std::vector<int16_t> d(200, 16000);
  return d;
}

SampleRef clickRef() {
  SampleRef r;
  r.data = clickData().data();
  r.frames = static_cast<uint32_t>(clickData().size());
  r.rate = kSampleRate;
  return r;
}

struct Rig {
  Rig() : project(new Project), engine(new Engine), player(*project, *engine) {
    engine->prepare();
    project->samples[0].path[0] = 'x';
    for (int t = 0; t < kTracks; ++t) project->tracks[t].sound.sample = 0;
    project->mix.delayReturn = 0;
    project->mix.reverbReturn = 0;
    player.setSample(0, clickRef());
  }
  void hit(int track, int step, int pattern = 0) {
    project->steps.findOrCreate(pattern, track, step);
  }
  // Renders `frames` frames and returns the frames where sound starts after silence.
  std::vector<uint64_t> onsets(int frames, bool skipEvery3rd = false) {
    std::vector<uint64_t> found;
    float block[kBlockFrames];
    bool sounding = false;
    for (int b = 0; b * kBlockFrames < frames; ++b) {
      if (skipEvery3rd && b % 3 == 2) {
        player.skip();
      } else {
        player.process();
      }
      engine->render(block);
      for (int n = 0; n < kBlockFrames; ++n) {
        const bool on = std::fabs(block[n]) > 0.001f;
        if (on && !sounding) found.push_back(static_cast<uint64_t>(b) * kBlockFrames + n);
        sounding = on;
      }
    }
    return found;
  }
  void play() {
    PlayerCommand c;
    c.type = PlayerCommand::Play;
    player.command(c);
  }

  std::unique_ptr<Project> project;
  std::unique_ptr<Engine> engine;
  Player player;
};

// At 120 BPM a sixteenth is 4000 frames.
constexpr int kSixteenth = 4000;

}  // namespace

// ---- Project ----

TEST(sistra_steps_keep_order_across_sixteen_tracks) {
  auto p = std::make_unique<Project>();
  p->steps.findOrCreate(3, 15, 63)->velocity = 7;
  p->steps.findOrCreate(0, 0, 0);
  p->steps.findOrCreate(3, 2, 5);
  CHECK_EQ(p->steps.size(), 3);
  CHECK_EQ(p->steps.find(3, 15, 63)->velocity, 7);
  CHECK(p->steps.find(3, 14, 63) == nullptr);
  int pat, track, step;
  p->steps.at(2, pat, track, step);
  CHECK_EQ(pat, 3);
  CHECK_EQ(track, 15);
  CHECK_EQ(step, 63);
  p->steps.clearTrack(3, 15);
  CHECK_EQ(p->steps.size(), 2);
  p->steps.copyPattern(3, 9);
  CHECK(p->steps.find(9, 2, 5) != nullptr);
  CHECK(p->steps.find(3, 2, 5) != nullptr);
  p->steps.clearPattern(3);
  CHECK(p->steps.find(3, 2, 5) == nullptr);
  CHECK(p->steps.find(9, 2, 5) != nullptr);
}

TEST(sistra_step_pool_says_when_full) {
  auto p = std::make_unique<Project>();
  int made = 0;
  for (int pat = 0; pat < kPatterns; ++pat) {
    for (int t = 0; t < kTracks; ++t) {
      for (int s = 0; s < 16; ++s) made += p->steps.findOrCreate(pat, t, s) ? 1 : 0;
    }
  }
  CHECK_EQ(made, kStepPoolSize);
}

TEST(sistra_locks_set_get_and_copy) {
  auto p = std::make_unique<Project>();
  CHECK(p->locks.set(1, 4, 7, Param::Cutoff, 30));
  CHECK(p->locks.set(1, 4, 7, Param::Pitch, 76));
  CHECK(p->locks.set(1, 4, 2, Param::Level, 10));
  CHECK_EQ(p->locks.get(1, 4, 7, Param::Cutoff), 30);
  CHECK_EQ(p->locks.get(1, 4, 7, Param::Level), -1);
  CHECK(p->locks.any(1, 4, 7));
  CHECK(!p->locks.any(1, 4, 8));
  int16_t all[static_cast<int>(Param::kCount)];
  p->locks.forStep(1, 4, 7, all);
  CHECK_EQ(all[static_cast<int>(Param::Pitch)], 76);
  CHECK_EQ(all[static_cast<int>(Param::Reverse)], -1);
  p->locks.copyPattern(1, 0);
  CHECK_EQ(p->locks.get(0, 4, 2, Param::Level), 10);
  p->locks.eraseStep(1, 4, 7);
  CHECK(!p->locks.any(1, 4, 7));
  CHECK_EQ(p->locks.size(), 4);  // pattern 0's three and pattern 1's one
}

TEST(sistra_slots_are_shared_and_freed) {
  auto p = std::make_unique<Project>();
  const int a = p->slotFor("drums/kick.wav", 32000);
  CHECK_EQ(p->slotFor("drums/kick.wav", 32000), a);
  const int b = p->slotFor("drums/kick.wav", 16000);
  CHECK(b != a);
  p->tracks[0].sound.sample = static_cast<uint8_t>(a);
  p->dropUnusedSlots();
  CHECK(p->samples[a].used());
  CHECK(!p->samples[b].used());
  // A lock that picks a slot keeps it.
  const int c = p->slotFor("hat.wav", 32000);
  p->locks.set(0, 1, 0, Param::Sample, static_cast<uint8_t>(c));
  p->dropUnusedSlots();
  CHECK(p->samples[c].used());
}

TEST(sistra_voice_follows_sound_and_locks) {
  auto p = std::make_unique<Project>();
  SampleRef table[kProjectSamples];
  table[2] = clickRef();
  p->tracks[0].sound.sample = 2;
  p->tracks[0].sound.pitch = 12;
  p->tracks[0].sound.filter = FilterType::LowPass;
  VoiceParams v = voiceFor(*p, 0, nullptr, table, 127);
  CHECK(std::fabs(v.pitch - 2.0f) < 0.001f);
  CHECK(v.sample.data == clickRef().data);
  int16_t locks[static_cast<int>(Param::kCount)];
  for (int16_t& l : locks) l = -1;
  locks[static_cast<int>(Param::Pitch)] = 64 - 12;
  locks[static_cast<int>(Param::Cutoff)] = 0;
  locks[static_cast<int>(Param::Reverse)] = 1;
  v = voiceFor(*p, 0, locks, table, 127);
  CHECK(std::fabs(v.pitch - 0.5f) < 0.001f);
  CHECK(v.cutoffHz < 25.0f);
  CHECK(v.reverse);
  CHECK(std::fabs(envelopeMs(127) - 10000.0f) < 1.0f);
  CHECK(std::fabs(cutoffHz(127) - 16000.0f) < 10.0f);
}

// ---- File ----

TEST(sistra_project_file_round_trips) {
  auto p = std::make_unique<Project>();
  p->bpmHundredths = 9350;
  p->swing = 62;
  p->externalClock = true;
  p->mix.delaySync = 5;
  p->mix.reverbSize = 111;
  p->chainLength = 2;
  p->chain[0] = {3, 2};
  p->chain[1] = {0, 1};
  const int slot = p->slotFor("textures/harbour rain.wav", 16000);
  const int mid = p->slotFor("drums/snare.wav", 24000);
  const int coded = p->slotFor("drums/snare.wav", 32000 | kAdpcmBit);
  CHECK(coded != mid && coded != p->slotFor("drums/snare.wav", 32000));
  Track& t = p->tracks[11];
  t.sound.sample = static_cast<uint8_t>(slot);
  t.sound.loopMode = LoopMode::PingPong;
  t.sound.start = 1234;
  t.sound.choke = 2;
  t.sound.poly = 3;
  t.stepTicks = 32;
  t.muted = true;
  p->lengths[3][11] = 48;
  Step* s = p->steps.findOrCreate(3, 11, 47);
  s->velocity = 90;
  s->ratchet = 3;
  s->nudge = -5;
  s->gate = 40;
  p->locks.set(3, 11, 47, Param::Start, 200);

  const int size = encodeProject(*p, nullptr, 0);
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  CHECK_EQ(encodeProject(*p, bytes.data(), size), size);
  CHECK(size < 1280);  // sparse: about a kilobyte, most of it the 16 sounds
  CHECK(bytes[0] == 'S' && bytes[1] == 'I' && bytes[2] == 'S' && bytes[3] == 'T');
  CHECK(decodeProject(bytes.data(), size, nullptr));
  auto q = std::make_unique<Project>();
  CHECK(decodeProject(bytes.data(), size, q.get()));
  CHECK_EQ(q->bpmHundredths, 9350);
  CHECK_EQ(q->swing, 62);
  CHECK(q->externalClock);
  CHECK_EQ(q->mix.reverbSize, 111);
  CHECK_EQ(q->chain[0].pattern, 3);
  CHECK(std::strcmp(q->samples[slot].path, "textures/harbour rain.wav") == 0);
  CHECK_EQ(q->samples[slot].rate, 16000);
  CHECK_EQ(q->samples[mid].rate, 24000);
  CHECK_EQ(q->samples[coded].rate, 32000 | kAdpcmBit);
  CHECK(q->tracks[11].sound.loopMode == LoopMode::PingPong);
  CHECK_EQ(q->tracks[11].sound.start, 1234);
  CHECK_EQ(q->tracks[11].stepTicks, 32);
  CHECK(q->tracks[11].muted);
  CHECK_EQ(q->lengths[3][11], 48);
  const Step* back = q->steps.find(3, 11, 47);
  CHECK(back != nullptr);
  CHECK_EQ(back->ratchet, 3);
  CHECK_EQ(back->nudge, -5);
  CHECK_EQ(q->locks.get(3, 11, 47, Param::Start), 200);
}

TEST(sistra_project_file_rejects_damage) {
  auto p = std::make_unique<Project>();
  p->steps.findOrCreate(0, 1, 2);
  p->steps.findOrCreate(0, 1, 3);
  p->locks.set(0, 1, 2, Param::Level, 5);
  const int size = encodeProject(*p, nullptr, 0);
  std::vector<uint8_t> good(static_cast<size_t>(size));
  encodeProject(*p, good.data(), size);
  auto keep = std::make_unique<Project>();
  keep->bpmHundredths = 7777;

  std::vector<uint8_t> bad = good;
  bad[0] = 'X';
  CHECK(!decodeProject(bad.data(), size, keep.get()));
  CHECK(!decodeProject(good.data(), size - 1, nullptr));
  bad = good;
  bad.push_back(0);
  CHECK(!decodeProject(bad.data(), size + 1, nullptr));
  // The two steps swapped: out of order.
  bad = good;
  const int locksAt = size - 2 - 4;
  const int stepsAt = locksAt - 2 * 7;
  for (int i = 0; i < 7; ++i) std::swap(bad[stepsAt + i], bad[stepsAt + 7 + i]);
  CHECK(!decodeProject(bad.data(), size, nullptr));
  // A lock value over its range.
  bad = good;
  bad[size - 1] = 200;
  CHECK(!decodeProject(bad.data(), size, nullptr));
  // Checking first leaves the live project alone.
  CHECK_EQ(keep->bpmHundredths, 7777);
}

// ---- Player ----

TEST(sistra_player_puts_steps_on_their_exact_frames) {
  auto rig = std::make_unique<Rig>();
  rig->hit(0, 0);
  rig->hit(0, 4);
  rig->hit(0, 11);
  rig->play();
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 16 + 2000);
  CHECK_EQ(on.size(), 4);  // and the pattern starts again
  CHECK_EQ(on[0], 0);
  CHECK_EQ(on[1], 4 * kSixteenth);
  CHECK_EQ(on[2], 11 * kSixteenth);
  CHECK_EQ(on[3], 16 * kSixteenth);
}

TEST(sistra_player_swings_the_offbeats) {
  auto rig = std::make_unique<Rig>();
  rig->project->swing = 75;
  rig->hit(0, 2);
  rig->hit(0, 3);
  rig->play();
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 5);
  CHECK_EQ(on.size(), 2);
  CHECK_EQ(on[0], 2 * kSixteenth);
  // Half a sixteenth late.
  CHECK(std::abs(static_cast<long long>(on[1]) - (3 * kSixteenth + kSixteenth / 2)) <= 1);
}

TEST(sistra_player_nudges_early_and_late) {
  auto rig = std::make_unique<Rig>();
  rig->hit(0, 2);
  rig->project->steps.find(0, 0, 2)->nudge = -6;  // a quarter of a step early
  rig->hit(0, 8);
  rig->project->steps.find(0, 0, 8)->nudge = 3;
  rig->play();
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 10);
  CHECK_EQ(on.size(), 2);
  CHECK(std::abs(static_cast<long long>(on[0]) - (2 * kSixteenth - kSixteenth / 4)) <= 1);
  CHECK(std::abs(static_cast<long long>(on[1]) - (8 * kSixteenth + kSixteenth / 8)) <= 1);
}

TEST(sistra_player_ratchets_probability_and_mute) {
  auto rig = std::make_unique<Rig>();
  rig->hit(0, 1);
  rig->project->steps.find(0, 0, 1)->ratchet = 4;
  rig->hit(1, 5);
  rig->project->steps.find(0, 1, 5)->probability = 0;
  rig->hit(2, 7);
  rig->project->tracks[2].muted = true;
  rig->play();
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 12);
  // Four quick hits on step 1, short enough to separate; nothing else.
  CHECK_EQ(on.size(), 4);
  CHECK_EQ(on[0], kSixteenth);
  CHECK_EQ(on[3], kSixteenth + 3 * kSixteenth / 4);
}

TEST(sistra_player_tracks_loop_at_their_own_length) {
  auto rig = std::make_unique<Rig>();
  rig->project->lengths[0][0] = 16;
  rig->project->lengths[0][1] = 3;
  rig->hit(1, 0);
  rig->play();
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 10);
  CHECK_EQ(on.size(), 4);  // steps 0, 3, 6, 9
  CHECK_EQ(on[1], 3 * kSixteenth);
  CHECK_EQ(rig->player.trackStep(1), 0);
}

TEST(sistra_player_switches_pattern_at_the_end) {
  auto rig = std::make_unique<Rig>();
  rig->hit(0, 0, 0);
  rig->hit(0, 2, 1);
  rig->play();
  rig->onsets(kSixteenth * 4);
  PlayerCommand q;
  q.type = PlayerCommand::QueuePattern;
  q.value = 1;
  rig->player.command(q);
  CHECK_EQ(rig->player.pattern(), 0);
  CHECK_EQ(rig->player.queuedPattern(), 1);
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 15);
  CHECK_EQ(rig->player.pattern(), 1);
  CHECK_EQ(on.size(), 1);  // pattern 1's step 2, after the rest of pattern 0
  if (!on.empty()) CHECK_EQ(on[0], (16 - 4 + 2) * kSixteenth);
}

TEST(sistra_player_follows_a_chain) {
  auto rig = std::make_unique<Rig>();
  rig->project->chainLength = 2;
  rig->project->chain[0] = {2, 2};
  rig->project->chain[1] = {5, 1};
  rig->play();
  CHECK_EQ(rig->player.pattern(), 2);
  rig->onsets(kSixteenth * 16 * 2 + 100);
  CHECK_EQ(rig->player.pattern(), 5);
  CHECK_EQ(rig->player.chainIndex(), 1);
  rig->onsets(kSixteenth * 16);
  CHECK_EQ(rig->player.pattern(), 2);
}

TEST(sistra_player_keeps_time_through_skipped_blocks) {
  auto rig = std::make_unique<Rig>();
  for (int s = 0; s < 16; s += 2) rig->hit(0, s);
  rig->play();
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 16, true);
  CHECK_EQ(on.size(), 8);
  // No hit is more than two blocks late, and none drift.
  for (size_t i = 0; i < on.size(); ++i) {
    const long long want = static_cast<long long>(i) * 2 * kSixteenth;
    CHECK(static_cast<long long>(on[i]) >= want);
    CHECK(static_cast<long long>(on[i]) - want <= 2 * kBlockFrames);
  }
}

TEST(sistra_player_follows_midi_clock) {
  auto rig = std::make_unique<Rig>();
  rig->project->externalClock = true;
  rig->hit(0, 0);
  rig->hit(0, 4);
  // 100 BPM: 24 clocks a beat, 800 frames apart.
  rig->player.midi(midi::Event::realtime(midi::kStart));
  std::vector<uint64_t> on;
  float block[kBlockFrames];
  bool sounding = false;
  int nextClock = 0;
  for (int b = 0; b < 400; ++b) {
    const int blockStart = b * kBlockFrames;
    while (nextClock < blockStart + kBlockFrames) {
      if (nextClock >= blockStart) rig->player.midi(midi::Event::realtime(midi::kClock));
      nextClock += 800;
    }
    rig->player.process();
    rig->engine->render(block);
    for (int n = 0; n < kBlockFrames; ++n) {
      const bool s = std::fabs(block[n]) > 0.001f;
      if (s && !sounding) on.push_back(static_cast<uint64_t>(blockStart + n));
      sounding = s;
    }
  }
  CHECK(on.size() >= 2);
  // Step 4 is a beat in: 24 clocks, 19200 frames, give or take a block.
  if (on.size() >= 2) CHECK(std::abs(static_cast<long long>(on[1] - on[0]) - 19200) <= 64);
  CHECK(std::abs(static_cast<int>(rig->player.bpmHundredths()) - 10000) < 50);
  rig->player.midi(midi::Event::realtime(midi::kStop));
  CHECK(!rig->player.playing());
}

TEST(sistra_player_midi_notes_play_tracks) {
  auto rig = std::make_unique<Rig>();
  rig->player.midi(midi::Event::noteOn(9, 38, 100));  // drum channel: track 3
  float block[kBlockFrames];
  rig->engine->render(block);
  CHECK_EQ(rig->engine->activeVoices(), 1);
  CHECK(rig->engine->playhead(2) >= 0.0f);
  rig->player.midi(midi::Event::noteOn(4, 72, 100));  // channel 5: track 5, an octave up
  rig->engine->render(block);
  CHECK(rig->engine->playhead(4) >= 0.0f);
  CHECK_EQ(rig->player.hits(4), 1);
}

TEST(sistra_player_long_gate_does_not_cut_the_next_hit) {
  auto rig = std::make_unique<Rig>();
  static std::vector<int16_t> held(32000, 12000);
  SampleRef r;
  r.data = held.data();
  r.frames = static_cast<uint32_t>(held.size());
  rig->player.setSample(0, r);
  Sound& s = rig->project->tracks[0].sound;
  s.oneShot = false;
  s.poly = 2;
  s.release = 1;
  rig->hit(0, 0);
  rig->project->steps.find(0, 0, 0)->gate = 3 * kGateUnit;  // three steps long
  rig->hit(0, 1);
  rig->project->steps.find(0, 0, 1)->gate = 4 * kGateUnit;  // to step 5
  rig->play();
  rig->onsets(kSixteenth * 3 + kSixteenth / 2);
  // Step 0's note has ended by now; step 1's must still be going.
  CHECK(rig->engine->playhead(0) >= 0.0f);
  CHECK_EQ(rig->engine->activeVoices(), 1);
}

TEST(sistra_player_midi_note_map_and_channels) {
  auto rig = std::make_unique<Rig>();
  rig->project->tracks[3].note = 50;
  rig->project->midiChannel = 0;  // drums on channel 1
  rig->player.midi(midi::Event::noteOn(0, 50, 100));
  CHECK_EQ(rig->player.hits(3), 1);
  // Channel 1 is the drum channel now, so it doesn't play track 1 chromatically.
  CHECK_EQ(rig->player.hits(0), 0);
  // Channel 10 is just track 10's own now.
  rig->player.midi(midi::Event::noteOn(9, 60, 100));
  CHECK_EQ(rig->player.hits(9), 1);
  // Notes are ignored for clock and transport when not following.
  rig->player.midi(midi::Event::realtime(midi::kStart));
  CHECK(!rig->player.playing());
  rig->project->externalClock = true;
  rig->player.midi(midi::Event::realtime(midi::kStart));
  CHECK(rig->player.playing());
  rig->player.midi(midi::Event::realtime(midi::kStop));
  CHECK(!rig->player.playing());
  rig->player.midi(midi::Event::realtime(midi::kContinue));
  CHECK(rig->player.playing());
}

// ---- Modulation and the board's motion

TEST(sistra_shake_stutters_the_shake_track) {
  auto rig = std::make_unique<Rig>();
  rig->project->mix.shakeTrack = 3;  // track 3, playing or not
  rig->project->mix.shakeRepeats = 3;
  rig->player.setMotion(0.0f, 0.0f, 7);  // where the count was: no shake
  CHECK(rig->onsets(kSixteenth).empty());
  rig->player.setMotion(0.0f, 0.0f, 8);
  const std::vector<uint64_t> on = rig->onsets(kSixteenth * 4);
  CHECK_EQ(on.size(), 3);
  if (on.size() == 3) {
    CHECK_EQ(on[1] - on[0], kSixteenth);
    CHECK_EQ(on[2] - on[1], kSixteenth);
  }
  CHECK_EQ(rig->player.hits(2), 3);
  // No shake track: a shake plays nothing.
  rig->project->mix.shakeTrack = 0;
  rig->player.setMotion(0.0f, 0.0f, 9);
  CHECK(rig->onsets(kSixteenth * 2).empty());
}

TEST(sistra_hits_take_their_modulation_and_locks) {
  auto p = std::make_unique<Project>();
  Sound& s = p->tracks[5].sound;
  s.lfoTarget = ModTarget::Cutoff;
  s.lfoDepth = 40;
  s.lfoRate = 4;  // 1 bar
  s.fenvAmount = -50;
  s.tiltXTarget = ModTarget::Pitch;
  s.tiltXDepth = 25;
  s.velCutoff = 100;
  s.cutoff = 64;
  VoiceParams plain = voiceFor(*p, 5, nullptr, nullptr, 127);
  CHECK(plain.mod.lfoTarget == ModTarget::Cutoff);
  CHECK_EQ(plain.mod.lfoDepth, 40);
  CHECK_EQ(plain.mod.lfoCentiHz, 50);  // a bar at 120 BPM: 0.5Hz
  CHECK(std::fabs(plain.mod.fenvOctaves() + 2.0f) < 1e-5f);
  CHECK_EQ(plain.mod.tiltXDepth, 25);
  // Full velocity opens the filter four octaves.
  CHECK(std::fabs(plain.cutoffHz / cutoffHz(64) - 16.0f) < 0.01f);
  // A step's locks set the depths for itself.
  int16_t locks[static_cast<int>(Param::kCount)];
  for (int16_t& l : locks) l = -1;
  locks[static_cast<int>(Param::LfoDepth)] = 100 - 80;
  locks[static_cast<int>(Param::FenvAmount)] = 100;
  const VoiceParams locked = voiceFor(*p, 5, locks, nullptr, 127);
  CHECK_EQ(locked.mod.lfoDepth, -80);
  CHECK_EQ(locked.mod.fenvAmount, 0);
  CHECK_EQ(lockDefault(p->tracks[5], Param::LfoDepth), 140);
  CHECK_EQ(lockMax(Param::FenvAmount), 200);
  // A sound with no modulation: nothing moves.
  CHECK(!voiceFor(*p, 0, nullptr, nullptr, 100).mod.active());
}

TEST(sistra_project_file_keeps_modulation) {
  auto p = std::make_unique<Project>();
  Sound& s = p->tracks[9].sound;
  s.lfoShape = LfoShape::Smooth;
  s.lfoRate = 13;
  s.lfoTarget = ModTarget::Level;
  s.lfoTrigger = LfoTrigger::Shake;
  s.lfoDepth = -70;
  s.fenvAmount = 60;
  s.fenvDecay = 30;
  s.velCutoff = -20;
  s.tiltXTarget = ModTarget::Start;
  s.tiltYTarget = ModTarget::Cutoff;
  s.tiltXDepth = 10;
  s.tiltYDepth = -100;
  p->mix.shakeTrack = 16;
  p->mix.shakeRepeats = 8;
  p->mix.drive = 100;
  p->mix.grit = 27;
  p->locks.set(1, 9, 3, Param::FenvAmount, 0);
  const int size = encodeProject(*p, nullptr, 0);
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  encodeProject(*p, bytes.data(), size);
  auto q = std::make_unique<Project>();
  CHECK(decodeProject(bytes.data(), size, q.get()));
  const Sound& t = q->tracks[9].sound;
  CHECK(t.lfoShape == LfoShape::Smooth);
  CHECK_EQ(t.lfoRate, 13);
  CHECK(t.lfoTarget == ModTarget::Level);
  CHECK(t.lfoTrigger == LfoTrigger::Shake);
  CHECK_EQ(t.lfoDepth, -70);
  CHECK_EQ(t.fenvAmount, 60);
  CHECK_EQ(t.fenvDecay, 30);
  CHECK_EQ(t.velCutoff, -20);
  CHECK(t.tiltXTarget == ModTarget::Start);
  CHECK(t.tiltYTarget == ModTarget::Cutoff);
  CHECK_EQ(t.tiltXDepth, 10);
  CHECK_EQ(t.tiltYDepth, -100);
  CHECK_EQ(q->mix.shakeTrack, 16);
  CHECK_EQ(q->mix.shakeRepeats, 8);
  CHECK_EQ(q->mix.drive, 100);
  CHECK_EQ(q->mix.grit, 27);
  CHECK_EQ(q->locks.get(1, 9, 3, Param::FenvAmount), 0);
}

TEST(sistra_project_file_reads_version_1) {
  // A version 2 file of a project with no name, chain or samples, made version 1: no shake,
  // drive or grit bytes after the mix, and each sound without its last 12 bytes.
  auto p = std::make_unique<Project>();
  p->tracks[4].sound.pitch = 7;
  p->tracks[4].sound.lfoTarget = ModTarget::Pitch;  // dropped below
  p->tracks[4].sound.lfoDepth = 50;
  p->mix.master = 77;
  p->mix.drive = 50;  // dropped below
  p->locks.set(0, 4, 2, Param::Cutoff, 30);
  const int size = encodeProject(*p, nullptr, 0);
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  encodeProject(*p, bytes.data(), size);
  constexpr int kMixAt = 13;
  constexpr int kTracksAt = kMixAt + 13 + 1 + 1 + kPatterns * kTracks;
  constexpr int kTrackBytes = 24 + 12 + 4;
  for (int t = kTracks - 1; t >= 0; --t) {
    const auto at = bytes.begin() + kTracksAt + t * kTrackBytes + 24;
    bytes.erase(at, at + 12);
  }
  bytes.erase(bytes.begin() + kMixAt + 9, bytes.begin() + kMixAt + 13);
  bytes[4] = 1;
  auto q = std::make_unique<Project>();
  q->tracks[4].sound.tiltXDepth = 99;  // nothing left behind
  q->mix.shakeTrack = 5;
  CHECK(decodeProject(bytes.data(), static_cast<int>(bytes.size()), q.get()));
  CHECK_EQ(q->tracks[4].sound.pitch, 7);
  CHECK(q->tracks[4].sound.lfoTarget == ModTarget::Off);
  CHECK_EQ(q->tracks[4].sound.tiltXDepth, 0);
  CHECK_EQ(q->mix.master, 77);
  CHECK_EQ(q->mix.shakeTrack, 0);
  CHECK_EQ(q->mix.drive, 0);
  CHECK_EQ(q->locks.get(0, 4, 2, Param::Cutoff), 30);
}
