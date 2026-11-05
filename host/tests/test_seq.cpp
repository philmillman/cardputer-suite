#include <algorithm>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

#include "seq/sequencer.h"
#include "test.h"

using namespace seq;
using midi::Event;

namespace {

struct Logged {
  uint32_t tick;
  Event event;
};

// Records output and independently tracks what's sounding, so stuck notes show
// up regardless of how the sequencer counts them internally.
class Recorder : public midi::Sink {
 public:
  void send(const Event& e) override {
    log.push_back({tickNow, e});
    if (e.isNoteOn()) {
      if (on[e.channel()][e.d1]) ++doubleOns;
      on[e.channel()][e.d1] = true;
    } else if (e.isNoteOff()) {
      on[e.channel()][e.d1] = false;
    }
  }
  int soundingCount() const {
    int n = 0;
    for (const auto& ch : on) {
      for (bool b : ch) n += b ? 1 : 0;
    }
    return n;
  }
  std::vector<Logged> noteOns() const {
    std::vector<Logged> out;
    for (const Logged& l : log) {
      if (l.event.isNoteOn()) out.push_back(l);
    }
    return out;
  }
  int count(uint8_t status) const {
    int n = 0;
    for (const Logged& l : log) n += l.event.status == status ? 1 : 0;
    return n;
  }
  std::vector<Logged> log;
  uint32_t tickNow = 0;
  bool on[16][128] = {};
  int doubleOns = 0;
};

struct Rig {
  std::unique_ptr<Project> project = std::make_unique<Project>();
  Recorder out;
  std::unique_ptr<Sequencer> seq = std::make_unique<Sequencer>(*project, out);

  // At 125 BPM a tick is exactly 5000us, so each call below is exactly one tick.
  void advance(int ticks) {
    project->bpmHundredths = 12500;
    for (int i = 0; i < ticks; ++i) {
      seq->advanceMicros(5000);
      ++out.tickNow;
    }
  }
  void start() {
    project->bpmHundredths = 12500;
    seq->start();
    // start() fires tick 0 at once; the next advance() call runs tick 1.
    ++out.tickNow;
  }
};

std::vector<uint8_t> notesOf(const std::vector<Logged>& logged) {
  std::vector<uint8_t> n;
  for (const Logged& l : logged) n.push_back(l.event.d1);
  return n;
}

bool sameNotes(const std::vector<uint8_t>& a, std::initializer_list<int> b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
                                            [](uint8_t x, int y) { return x == y; });
}

}  // namespace

// Data model

TEST(step_pool_keeps_lookups_correct_across_inserts_and_erases) {
  auto pool = std::make_unique<StepPool>();
  CHECK(pool->find(0, 0, 0) == nullptr);
  pool->findOrCreate(3, 2, 10)->velocity = 33;
  pool->findOrCreate(0, 0, 0)->velocity = 11;
  pool->findOrCreate(3, 2, 5)->velocity = 22;
  pool->findOrCreate(15, 7, 63)->velocity = 44;
  CHECK_EQ(pool->size(), 4);
  CHECK_EQ(pool->find(3, 2, 10)->velocity, 33);
  CHECK_EQ(pool->find(0, 0, 0)->velocity, 11);
  CHECK_EQ(pool->find(3, 2, 5)->velocity, 22);
  CHECK_EQ(pool->find(15, 7, 63)->velocity, 44);
  CHECK_EQ(pool->findOrCreate(3, 2, 5)->velocity, 22);
  CHECK_EQ(pool->size(), 4);
  pool->erase(3, 2, 5);
  CHECK(pool->find(3, 2, 5) == nullptr);
  CHECK_EQ(pool->find(3, 2, 10)->velocity, 33);
  pool->clearPattern(3);
  CHECK(pool->find(3, 2, 10) == nullptr);
  CHECK_EQ(pool->find(0, 0, 0)->velocity, 11);
  CHECK_EQ(pool->find(15, 7, 63)->velocity, 44);
  CHECK_EQ(pool->size(), 2);
}

TEST(step_pool_reports_full) {
  auto pool = std::make_unique<StepPool>();
  int created = 0;
  for (int p = 0; p < kPatterns; ++p) {
    for (int t = 0; t < kTracks; ++t) {
      for (int s = 0; s < kMaxSteps; ++s) {
        if (pool->findOrCreate(static_cast<uint8_t>(p), static_cast<uint8_t>(t),
                               static_cast<uint8_t>(s))) {
          ++created;
        }
      }
    }
  }
  CHECK_EQ(created, kStepPoolSize);
  CHECK(pool->findOrCreate(15, 7, 63) == nullptr);
}

TEST(toggle_note_builds_and_clears_chords) {
  auto project = std::make_unique<Project>();
  for (uint8_t n = 60; n < 66; ++n) CHECK(project->toggleNote(0, 0, 0, n));
  CHECK(!project->toggleNote(0, 0, 0, 70));  // chord full
  CHECK_EQ(project->steps.find(0, 0, 0)->count, 6);
  CHECK(project->toggleNote(0, 0, 0, 62));
  CHECK_EQ(project->steps.find(0, 0, 0)->count, 5);
  for (uint8_t n : {60, 61, 63, 64, 65}) CHECK(project->toggleNote(0, 0, 0, n));
  CHECK(project->steps.find(0, 0, 0) == nullptr);  // empty step frees its slot
}

// Timing

TEST(clock_has_no_drift_over_ten_minutes) {
  auto project = std::make_unique<Project>();
  Recorder out;
  Sequencer seq(*project, out);
  project->bpmHundredths = 12000;
  seq.start();
  // Irregular timer calls, as the real task would make, totalling exactly 600s.
  const uint32_t pattern[] = {700, 1300, 950, 1050};
  uint64_t elapsed = 0;
  int i = 0;
  while (elapsed < 600000000ull) {
    const uint32_t us = pattern[i++ % 4];
    seq.advanceMicros(us);
    elapsed += us;
  }
  CHECK_EQ(elapsed, 600000000ull);
  // 120 BPM x 10 minutes x 24 clocks, plus the one sent at start.
  CHECK_EQ(out.count(midi::kClock), 28801);
  CHECK_EQ(out.count(midi::kStart), 1);
}

TEST(steps_fire_on_the_grid_with_the_right_gate) {
  Rig r;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->toggleNote(0, 0, 4, 64);
  r.project->steps.find(0, 0, 0)->gate = 50;
  r.start();
  r.advance(120);
  const auto ons = r.out.noteOns();
  CHECK_EQ(ons.size(), 2);
  CHECK_EQ(ons[0].tick, 0);
  CHECK_EQ(ons[0].event.d1, 60);
  CHECK_EQ(ons[1].tick, 96);
  CHECK_EQ(ons[1].event.d1, 64);
  int offTick = -1;
  for (const Logged& l : r.out.log) {
    if (l.event.isNoteOff() && l.event.d1 == 60) offTick = static_cast<int>(l.tick);
  }
  CHECK_EQ(offTick, 12);
}

TEST(step_chord_sends_all_notes_on_the_track_channel) {
  Rig r;
  r.project->tracks[2].channel = 9;
  for (uint8_t n : {48, 52, 55, 59, 62, 65}) r.project->toggleNote(0, 2, 0, n);
  r.start();
  r.advance(30);
  const auto ons = r.out.noteOns();
  CHECK_EQ(ons.size(), 6);
  for (const Logged& l : ons) {
    CHECK_EQ(l.event.channel(), 9);
    CHECK_EQ(l.tick, 0);
  }
  CHECK_EQ(r.out.soundingCount(), 0);
}

TEST(tracks_with_different_lengths_drift_apart) {
  Rig r;
  r.project->lengths[0][0] = 4;
  r.project->lengths[0][1] = 3;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->toggleNote(0, 1, 0, 70);
  r.start();
  r.advance(12 * 24 + 1);
  int a = 0, b = 0;
  std::vector<uint32_t> bTicks;
  for (const Logged& l : r.out.noteOns()) {
    if (l.event.d1 == 60) ++a;
    if (l.event.d1 == 70) {
      ++b;
      bTicks.push_back(l.tick);
    }
  }
  CHECK_EQ(a, 4);  // every 4 steps across 13 step starts: 0, 4, 8, 12
  CHECK_EQ(b, 5);  // every 3 steps: 0, 3, 6, 9, 12
  CHECK_EQ(bTicks[1], 72);
}

TEST(polymeter_survives_pattern_loop) {
  Rig r;
  r.project->patternTicks[0] = 96;  // shorter than the 16-step track
  r.project->lengths[0][0] = 16;
  r.project->toggleNote(0, 0, 8, 60);
  r.start();
  r.advance(24 * 9);
  const auto ons = r.out.noteOns();
  CHECK_EQ(ons.size(), 1);
  CHECK_EQ(ons[0].tick, 24 * 8);
}

TEST(probability_extremes_and_average) {
  {
    Rig r;
    r.project->lengths[0][0] = 1;
    r.project->toggleNote(0, 0, 0, 60);
    r.project->steps.find(0, 0, 0)->probability = 0;
    r.start();
    r.advance(24 * 200);
    CHECK_EQ(r.out.noteOns().size(), 0);
  }
  {
    Rig r;
    r.project->lengths[0][0] = 1;
    r.project->toggleNote(0, 0, 0, 60);
    r.project->steps.find(0, 0, 0)->probability = 50;
    r.start();
    r.advance(24 * 1000);
    const size_t n = r.out.noteOns().size();
    CHECK(n > 420 && n < 580);
  }
}

TEST(ratchet_splits_a_step_evenly) {
  Rig r;
  r.project->toggleNote(0, 0, 0, 60);
  Step* s = r.project->steps.find(0, 0, 0);
  s->ratchet = 4;
  s->gate = 50;
  r.start();
  r.advance(30);
  const auto ons = r.out.noteOns();
  CHECK_EQ(ons.size(), 4);
  for (size_t i = 0; i < ons.size(); ++i) CHECK_EQ(ons[i].tick, i * 6);
  CHECK_EQ(r.out.soundingCount(), 0);
}

TEST(muted_tracks_stay_silent) {
  Rig r;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->tracks[0].muted = true;
  r.start();
  r.advance(100);
  CHECK_EQ(r.out.noteOns().size(), 0);
}

TEST(long_gate_overlap_does_not_cut_the_next_note_early) {
  Rig r;
  r.project->lengths[0][0] = 2;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->toggleNote(0, 0, 1, 60);
  r.project->steps.find(0, 0, 0)->gate = 200;  // ends at tick 48
  r.project->steps.find(0, 0, 1)->gate = 200;  // starts at 24, ends at 72
  r.start();
  r.advance(60);
  CHECK(r.out.on[0][60]);
  CHECK_EQ(r.out.doubleOns, 0);
  // Stop before the third hit retriggers and confirm nothing stays on.
  r.seq->stop();
  CHECK_EQ(r.out.soundingCount(), 0);
}

// External clock

TEST(external_clock_drives_steps_and_ignores_internal_time) {
  Rig r;
  r.seq->setClockSource(ClockSource::External);
  r.project->toggleNote(0, 0, 0, 60);
  r.project->toggleNote(0, 0, 1, 62);
  r.seq->handleMidi(Event::realtime(midi::kStart));
  CHECK(r.seq->playing());
  CHECK_EQ(r.out.noteOns().size(), 0);  // nothing until the first clock
  r.seq->advanceMicros(10000000);
  CHECK_EQ(r.out.noteOns().size(), 0);
  r.seq->handleMidi(Event::realtime(midi::kClock));
  CHECK_EQ(r.out.noteOns().size(), 1);
  for (int i = 0; i < 5; ++i) r.seq->handleMidi(Event::realtime(midi::kClock));
  CHECK_EQ(r.out.noteOns().size(), 1);  // six clocks only reach the end of step 0
  r.seq->handleMidi(Event::realtime(midi::kClock));
  CHECK_EQ(r.out.noteOns().size(), 2);  // the seventh starts step 1
  CHECK_EQ(r.out.count(midi::kClock), 0);  // follower doesn't re-send clock
  r.seq->handleMidi(Event::realtime(midi::kStop));
  CHECK(!r.seq->playing());
  CHECK_EQ(r.out.soundingCount(), 0);
}

TEST(stopping_forgets_a_queued_pattern) {
  Rig r;
  r.start();
  r.seq->queuePattern(5);
  r.seq->stop();
  r.seq->start();
  r.advance(500);
  CHECK_EQ(r.seq->currentPattern(), 0);
}

TEST(transport_messages_and_resume) {
  Rig r;
  r.project->toggleNote(0, 0, 8, 60);
  r.start();
  r.advance(100);
  r.seq->stop();
  const int pos = r.seq->stepPosition(0);
  r.seq->resume();
  CHECK_EQ(r.seq->stepPosition(0), pos);
  CHECK_EQ(r.out.count(midi::kStart), 1);
  CHECK_EQ(r.out.count(midi::kStop), 1);
  CHECK_EQ(r.out.count(midi::kContinue), 1);
}

TEST(tap_tempo_averages_and_clamps) {
  auto project = std::make_unique<Project>();
  Recorder out;
  Sequencer seq(*project, out);
  CHECK_EQ(seq.tapTempo(0), 12000);  // first tap changes nothing
  CHECK_EQ(seq.tapTempo(500000), 12000);
  CHECK_EQ(seq.tapTempo(1000000), 12000);
  CHECK_EQ(seq.tapTempo(1400000), 12857);  // 500, 500, 400ms average 466.7ms
  // A long gap starts over rather than averaging in the pause.
  seq.tapTempo(9000000);
  CHECK_EQ(project->bpmHundredths, 12857);
  CHECK_EQ(seq.tapTempo(9010000), 30000);  // clamped
}

// Arpeggiator

namespace {
std::vector<uint8_t> runArp(ArpMode mode, uint8_t octaves, int hits) {
  Rig r;
  r.project->tracks[0].arp.mode = mode;
  r.project->tracks[0].arp.rateTicks = 6;
  r.project->tracks[0].arp.octaves = octaves;
  r.project->lengths[0][0] = 64;
  for (uint8_t n : {67, 60, 64}) r.project->toggleNote(0, 0, 0, n);  // out of order on purpose
  Step* s = r.project->steps.find(0, 0, 0);
  s->gate = 255;
  r.project->tracks[0].stepTicks = 96;
  r.start();
  r.advance(6 * hits - 1);
  return notesOf(r.out.noteOns());
}
}  // namespace

TEST(arp_up) { CHECK(sameNotes(runArp(ArpMode::Up, 1, 5), {60, 64, 67, 60, 64})); }
TEST(arp_down) { CHECK(sameNotes(runArp(ArpMode::Down, 1, 5), {67, 64, 60, 67, 64})); }
TEST(arp_up_down_does_not_repeat_the_ends) {
  CHECK(sameNotes(runArp(ArpMode::UpDown, 1, 7), {60, 64, 67, 64, 60, 64, 67}));
}
TEST(arp_as_played_keeps_entry_order) {
  CHECK(sameNotes(runArp(ArpMode::AsPlayed, 1, 4), {67, 60, 64, 67}));
}
TEST(arp_octaves) {
  CHECK(sameNotes(runArp(ArpMode::Up, 2, 7), {60, 64, 67, 72, 76, 79, 60}));
}
TEST(arp_random_stays_in_the_chord) {
  for (uint8_t n : runArp(ArpMode::Random, 1, 40)) CHECK(n == 60 || n == 64 || n == 67);
}

TEST(arp_stops_when_the_step_gate_ends) {
  Rig r;
  r.project->tracks[0].arp.mode = ArpMode::Up;
  r.project->tracks[0].arp.rateTicks = 6;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->steps.find(0, 0, 0)->gate = 100;  // 24 ticks
  r.start();
  r.advance(90);
  CHECK_EQ(r.out.noteOns().size(), 4);
  CHECK_EQ(r.out.soundingCount(), 0);
}

// MIDI effects

namespace {
std::vector<Logged> runFx(const FxConfig& fx, uint8_t note, int ticks = 30, uint8_t velocity = 100) {
  Rig r;
  r.project->tracks[0].fx = fx;
  r.project->toggleNote(0, 0, 0, note);
  r.project->steps.find(0, 0, 0)->velocity = velocity;
  r.start();
  r.advance(ticks);
  return r.out.noteOns();
}
}  // namespace

TEST(fx_transpose_and_chord) {
  FxConfig fx;
  fx.transpose = -12;
  fx.chord = ChordGen::Minor7;
  CHECK(sameNotes(notesOf(runFx(fx, 72)), {60, 63, 67, 70}));
}

TEST(fx_scale_snap_ties_downward_and_dedupes) {
  FxConfig fx;
  fx.scale = Scale::Major;
  fx.scaleRoot = 0;
  CHECK(sameNotes(notesOf(runFx(fx, 61)), {60}));  // C# to C
  CHECK(sameNotes(notesOf(runFx(fx, 66)), {65}));  // F# to F
  fx.chord = ChordGen::Minor;
  CHECK(sameNotes(notesOf(runFx(fx, 60)), {60, 62, 67}));  // Eb snaps to D
}

TEST(fx_scale_snap_honours_the_root) {
  FxConfig fx;
  fx.scale = Scale::MinorPentatonic;
  fx.scaleRoot = 9;  // A: A C D E G
  CHECK(sameNotes(notesOf(runFx(fx, 70)), {69}));  // Bb to A
  CHECK(sameNotes(notesOf(runFx(fx, 71)), {72}));  // B to C (nearest)
}

TEST(fx_notes_outside_midi_range_are_skipped) {
  FxConfig fx;
  fx.chord = ChordGen::Octave;
  CHECK(sameNotes(notesOf(runFx(fx, 120)), {120}));
}

TEST(fx_echo_timing_and_decay) {
  FxConfig fx;
  fx.echoRepeats = 3;
  fx.echoTicks = 12;
  fx.echoDecay = 50;
  const auto ons = runFx(fx, 60, 60);
  CHECK_EQ(ons.size(), 4);
  CHECK_EQ(ons[1].tick, 12);
  CHECK_EQ(ons[3].tick, 36);
  CHECK_EQ(ons[0].event.d2, 100);
  CHECK_EQ(ons[1].event.d2, 50);
  CHECK_EQ(ons[2].event.d2, 25);
  CHECK_EQ(ons[3].event.d2, 12);
}

TEST(fx_echo_stops_when_velocity_reaches_zero) {
  FxConfig fx;
  fx.echoRepeats = 200;
  fx.echoTicks = 1;
  fx.echoDecay = 10;
  CHECK_EQ(runFx(fx, 60, 60).size(), 3);  // 100, 10, 1
}

TEST(fx_velocity_curves) {
  FxConfig fx;
  fx.curve = VelocityCurve::Fixed;
  fx.curveAmount = 77;
  CHECK_EQ(runFx(fx, 60)[0].event.d2, 77);
  fx.curve = VelocityCurve::Scale;
  fx.curveAmount = 50;
  CHECK_EQ(runFx(fx, 60)[0].event.d2, 50);
  fx.curve = VelocityCurve::Compress;
  fx.curveAmount = 60;
  CHECK_EQ(runFx(fx, 60)[0].event.d2, 80);
  fx.curve = VelocityCurve::Scale;
  fx.curveAmount = 0;
  CHECK_EQ(runFx(fx, 60)[0].event.d2, 1);  // never a velocity 0 note-off in disguise
}

TEST(fx_humanize_stays_within_limits) {
  Rig r;
  r.project->tracks[0].fx.humanizeTicks = 5;
  r.project->tracks[0].fx.humanizeVelocity = 10;
  r.project->lengths[0][0] = 1;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->steps.find(0, 0, 0)->gate = 10;
  r.start();
  r.advance(24 * 200);
  std::vector<int> seenLate(6, 0);
  int velocityMoved = 0;
  for (const Logged& l : r.out.noteOns()) {
    const int late = static_cast<int>(l.tick % 24);
    CHECK(late <= 5);
    seenLate[static_cast<size_t>(late)]++;
    CHECK(l.event.d2 >= 90 && l.event.d2 <= 110);
    velocityMoved += l.event.d2 != 100;
  }
  CHECK(velocityMoved > 100);
  for (int n : seenLate) CHECK(n > 0);
  r.seq->stop();
  CHECK_EQ(r.out.soundingCount(), 0);
}

// CC lanes

namespace {
std::vector<int> runLane(CcShape shape, uint8_t low, uint8_t high) {
  Rig r;
  CcLane& lane = r.project->tracks[3].lanes[1];
  r.project->tracks[3].channel = 4;
  lane.shape = shape;
  lane.cc = 21;
  lane.low = low;
  lane.high = high;
  lane.periodTicks = 96;
  r.start();
  r.advance(96 * 3);
  std::vector<int> values;
  for (const Logged& l : r.out.log) {
    if (l.event.type() == midi::kControlChange) {
      CHECK_EQ(l.event.channel(), 4);
      CHECK_EQ(l.event.d1, 21);
      values.push_back(l.event.d2);
    }
  }
  return values;
}
}  // namespace

TEST(lanes_cover_the_range_for_every_shape) {
  for (CcShape shape : {CcShape::Sine, CcShape::Triangle, CcShape::Ramp, CcShape::Saw,
                        CcShape::Square}) {
    const auto v = runLane(shape, 20, 100);
    CHECK(!v.empty());
    const int lo = *std::min_element(v.begin(), v.end());
    const int hi = *std::max_element(v.begin(), v.end());
    CHECK(lo >= 20 && hi <= 100);
    CHECK(lo <= 25 && hi >= 90);
  }
  for (CcShape shape : {CcShape::SampleHold, CcShape::SmoothRandom}) {
    for (int value : runLane(shape, 40, 60)) CHECK(value >= 40 && value <= 60);
  }
}

TEST(lanes_only_send_when_the_value_changes) {
  // Square wave over 3 cycles: at most 6 changes, not one per clock.
  CHECK(runLane(CcShape::Square, 0, 127).size() <= 7);
}

TEST(lanes_at_midi_clock_rate_at_most) {
  CHECK(runLane(CcShape::Ramp, 0, 127).size() <= 3 * 24 + 1);
}

// Patterns

TEST(queued_pattern_switches_on_the_boundary) {
  Rig r;
  r.project->patternTicks[0] = 96;
  r.project->lengths[0][0] = 4;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->toggleNote(1, 0, 0, 72);
  r.start();
  r.advance(24);
  r.seq->queuePattern(1);
  CHECK_EQ(r.seq->currentPattern(), 0);
  r.advance(100);
  CHECK_EQ(r.seq->currentPattern(), 1);
  const auto ons = r.out.noteOns();
  CHECK_EQ(ons[0].event.d1, 60);
  CHECK_EQ(ons[1].event.d1, 72);
  CHECK_EQ(ons[1].tick, 96);
}

TEST(chain_plays_entries_with_repeats_and_loops) {
  Rig r;
  for (uint8_t p = 0; p < 3; ++p) {
    r.project->patternTicks[p] = 24;
    r.project->lengths[p][0] = 1;
    r.project->toggleNote(p, 0, 0, static_cast<uint8_t>(60 + p));
  }
  r.project->chain[0] = {2, 2};
  r.project->chain[1] = {1, 1};
  r.project->chainLength = 2;
  r.seq->setChainMode(true);
  r.start();
  r.advance(24 * 6 - 1);
  CHECK(sameNotes(notesOf(r.out.noteOns()), {62, 62, 61, 62, 62, 61}));
}

// Live input

TEST(live_notes_go_through_fx_and_off_matches_on_after_changes) {
  Rig r;
  r.project->tracks[1].channel = 6;
  r.project->tracks[1].fx.transpose = 12;
  r.project->tracks[1].fx.chord = ChordGen::Fifth;
  r.seq->setLiveTrack(1);
  r.seq->liveNoteOn(60, 90);
  CHECK(r.out.on[6][72]);
  CHECK(r.out.on[6][79]);
  // Changing settings while the key is down must not strand those notes.
  r.project->tracks[1].fx.transpose = 0;
  r.project->tracks[1].channel = 2;
  r.seq->setLiveTrack(3);
  r.seq->liveNoteOff(60);
  CHECK_EQ(r.out.soundingCount(), 0);
}

TEST(live_arp_runs_while_transport_is_stopped) {
  Rig r;
  r.project->tracks[0].arp.mode = ArpMode::Up;
  r.project->tracks[0].arp.rateTicks = 6;
  r.seq->handleMidi(Event::noteOn(0, 60, 100));
  r.seq->handleMidi(Event::noteOn(0, 64, 100));
  r.advance(23);
  CHECK(sameNotes(notesOf(r.out.noteOns()), {60, 64, 60, 64}));
  r.seq->handleMidi(Event::noteOff(0, 60));
  r.seq->handleMidi(Event::noteOff(0, 64));
  r.advance(30);
  CHECK_EQ(r.out.soundingCount(), 0);
  CHECK_EQ(r.out.noteOns().size(), 4);
  CHECK(!r.seq->playing());
}

TEST(live_arp_overrides_step_arp_until_released) {
  Rig r;
  r.project->tracks[0].arp.mode = ArpMode::Up;
  r.project->tracks[0].arp.rateTicks = 6;
  r.project->lengths[0][0] = 1;
  r.project->toggleNote(0, 0, 0, 40);
  r.seq->liveNoteOn(80, 100);
  r.start();
  r.advance(40);
  for (uint8_t n : notesOf(r.out.noteOns())) CHECK_EQ(n, 80);
  r.seq->liveNoteOff(80);
  r.advance(40);
  CHECK_EQ(r.out.noteOns().back().event.d1, 40);
}

TEST(live_table_overflow_is_counted_and_safe) {
  Rig r;
  for (uint8_t n = 40; n < 60; ++n) r.seq->liveNoteOn(n, 100);
  CHECK(r.seq->droppedNotes() > 0);
  for (uint8_t n = 40; n < 60; ++n) r.seq->liveNoteOff(n);
  CHECK_EQ(r.out.soundingCount(), 0);
}

// Robustness

TEST(scheduler_overflow_never_sticks_a_note) {
  Rig r;
  for (uint8_t t = 0; t < kTracks; ++t) {
    r.project->tracks[t].fx.echoRepeats = 40;
    r.project->tracks[t].fx.echoTicks = 24;
    r.project->tracks[t].fx.echoDecay = 99;
    r.project->tracks[t].fx.chord = ChordGen::Major7;
    r.project->lengths[0][t] = 1;
    for (uint8_t n = 0; n < 6; ++n) {
      r.project->toggleNote(0, t, 0, static_cast<uint8_t>(40 + t + n * 5));
    }
  }
  r.start();
  r.advance(500);
  CHECK(r.seq->droppedNotes() > 0);
  for (uint8_t t = 0; t < kTracks; ++t) r.project->tracks[t].muted = true;
  r.advance(24 * 80);
  CHECK_EQ(r.out.soundingCount(), 0);
}

TEST(stress_random_edits_while_playing_leave_nothing_stuck) {
  Rig r;
  std::mt19937 rng(42);
  const auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<uint32_t>(n)); };
  r.start();
  for (int i = 0; i < 40000; ++i) {
    const auto track = static_cast<uint8_t>(pick(kTracks));
    const auto pattern = static_cast<uint8_t>(pick(3));
    Track& t = r.project->tracks[track];
    switch (pick(14)) {
      case 0:
      case 1:
      case 2:
        r.project->toggleNote(pattern, track, static_cast<uint8_t>(pick(kMaxSteps)),
                              static_cast<uint8_t>(pick(128)));
        break;
      case 3:
        t.arp.mode = static_cast<ArpMode>(pick(6));
        t.arp.rateTicks = static_cast<uint8_t>(pick(48));  // includes 0
        t.arp.octaves = static_cast<uint8_t>(pick(6));
        break;
      case 4:
        t.fx.transpose = static_cast<int8_t>(pick(49) - 24);
        t.fx.scale = static_cast<Scale>(pick(static_cast<int>(Scale::kCount)));
        t.fx.chord = static_cast<ChordGen>(pick(static_cast<int>(ChordGen::kCount)));
        break;
      case 5:
        t.fx.echoRepeats = static_cast<uint8_t>(pick(5));
        t.fx.humanizeTicks = static_cast<uint8_t>(pick(10));
        break;
      case 6:
        t.stepTicks = static_cast<uint8_t>(pick(49));  // includes 0
        r.project->lengths[pattern][track] = static_cast<uint8_t>(pick(kMaxSteps + 1));
        break;
      case 7:
        t.muted = pick(2) == 0;
        break;
      case 8:
        r.seq->queuePattern(pattern);
        break;
      case 9:
        r.seq->setLiveTrack(track);
        r.seq->liveNoteOn(static_cast<uint8_t>(pick(128)), static_cast<uint8_t>(1 + pick(127)));
        break;
      case 10:
        for (uint8_t n = 0; n < 128; ++n) {
          if (pick(16) == 0) r.seq->liveNoteOff(n);
        }
        break;
      case 11:
        t.channel = static_cast<uint8_t>(pick(16));
        break;
      case 12:
        if (pick(50) == 0) {
          r.seq->stop();
          CHECK_EQ(r.out.soundingCount(), 0);
          r.seq->start();
        }
        break;
      default:
        break;
    }
    r.advance(pick(12));
  }
  r.seq->stop();
  CHECK_EQ(r.out.soundingCount(), 0);
}

// Together with the synth's budget this leaves the rest of internal RAM for
// display, USB and task stacks. Only one mode runs at a time, so these don't add
// up, but saved projects need to fit in memory alongside either.
TEST(sequencer_fits_ram_budget) {
  CHECK(sizeof(Project) <= 40 * 1024);
  CHECK(sizeof(Sequencer) <= 8 * 1024);
}
