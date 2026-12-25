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

// CC modulation

namespace {
constexpr uint8_t kModCc = 21;

std::vector<Logged> modCcs(const Rig& r, uint8_t cc = kModCc) {
  std::vector<Logged> out;
  for (const Logged& l : r.out.log) {
    if (l.event.type() == midi::kControlChange && l.event.d1 == cc) out.push_back(l);
  }
  return out;
}

// The value the receiving synth holds at the end of a tick.
int ccAt(const Rig& r, uint32_t tick) {
  int value = -1;
  for (const Logged& l : modCcs(r)) {
    if (l.tick <= tick) value = l.event.d2;
  }
  return value;
}

int countValue(const Rig& r, int value) {
  int n = 0;
  for (const Logged& l : modCcs(r)) n += l.event.d2 == value ? 1 : 0;
  return n;
}

int peak(const Rig& r) {
  int value = -1;
  for (const Logged& l : modCcs(r)) value = std::max<int>(value, l.event.d2);
  return value;
}

CcMod& setUpLfo(Rig& r, LfoShape shape, uint8_t low, uint8_t high) {
  CcMod& mod = r.project->tracks[3].mods[1];
  r.project->tracks[3].channel = 4;
  mod.source = ModSource::Lfo;
  mod.cc = kModCc;
  mod.low = low;
  mod.high = high;
  mod.lfo.shape = shape;
  mod.lfo.periodTicks = 96;
  return mod;
}

std::vector<int> runLfo(LfoShape shape, uint8_t low, uint8_t high) {
  Rig r;
  setUpLfo(r, shape, low, high);
  r.start();
  r.advance(96 * 3);
  std::vector<int> values;
  for (const Logged& l : modCcs(r)) {
    CHECK_EQ(l.event.channel(), 4);
    values.push_back(l.event.d2);
  }
  return values;
}

CcMod& setUpEnv(Rig& r, uint16_t attack, uint16_t decay, uint8_t sustain, uint16_t release) {
  CcMod& mod = r.project->tracks[0].mods[0];
  mod.source = ModSource::Envelope;
  mod.cc = kModCc;
  mod.env.attackTicks = attack;
  mod.env.decayTicks = decay;
  mod.env.sustain = sustain;
  mod.env.releaseTicks = release;
  return mod;
}

// One note on the first step of track 0.
Step& addNote(Rig& r, uint8_t gate) {
  r.project->toggleNote(0, 0, 0, 60);
  Step* step = r.project->steps.find(0, 0, 0);
  step->gate = gate;
  return *step;
}
}  // namespace

TEST(lfo_covers_the_range_for_every_shape) {
  for (LfoShape shape : {LfoShape::Sine, LfoShape::Triangle, LfoShape::Ramp, LfoShape::Saw,
                         LfoShape::Square}) {
    const auto v = runLfo(shape, 20, 100);
    CHECK(!v.empty());
    const int lo = *std::min_element(v.begin(), v.end());
    const int hi = *std::max_element(v.begin(), v.end());
    CHECK(lo >= 20 && hi <= 100);
    CHECK(lo <= 25 && hi >= 90);
  }
  for (LfoShape shape : {LfoShape::SampleHold, LfoShape::SmoothRandom}) {
    for (int value : runLfo(shape, 40, 60)) CHECK(value >= 40 && value <= 60);
  }
}

TEST(lfo_only_sends_when_the_value_changes) {
  // Square wave over 3 cycles: at most 6 changes, not one per update.
  CHECK(runLfo(LfoShape::Square, 0, 127).size() <= 7);
}

TEST(lfo_updates_at_48_ppqn_at_most) {
  CHECK(runLfo(LfoShape::Ramp, 0, 127).size() <= 3 * 48 + 1);
}

TEST(lfo_lines_up_with_the_transport_whenever_it_starts) {
  const auto run = [](int idleTicks) {
    Rig r;
    setUpLfo(r, LfoShape::Ramp, 0, 127);
    r.advance(idleTicks);
    r.out.tickNow = 0;
    r.start();
    r.advance(200);
    return modCcs(r);
  };
  const auto a = run(0);
  const auto b = run(37);
  CHECK_EQ(a.size(), b.size());
  for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
    CHECK_EQ(a[i].tick, b[i].tick);
    CHECK_EQ(a[i].event.d2, b[i].event.d2);
  }
  CHECK_EQ(a.front().tick, 0);
  CHECK_EQ(a.front().event.d2, 0);
}

TEST(lfo_restarts_from_the_top_when_the_transport_restarts) {
  Rig r;
  setUpLfo(r, LfoShape::Ramp, 0, 127);
  r.start();
  r.advance(50);
  r.seq->stop();
  r.out.log.clear();
  r.start();
  CHECK_EQ(modCcs(r).front().event.d2, 0);
}

TEST(lfo_phase_offsets_the_cycle) {
  Rig r;
  setUpLfo(r, LfoShape::Ramp, 0, 100).lfo.phase = 25;
  r.start();
  CHECK_EQ(modCcs(r).front().event.d2, 25);
}

TEST(lfo_retrigger_restarts_on_each_note) {
  const auto run = [](bool retrigger) {
    Rig r;
    setUpLfo(r, LfoShape::Ramp, 0, 127).lfo.retrigger = retrigger;
    for (uint8_t step = 0; step < 16; ++step) r.project->toggleNote(0, 3, step, 60);
    r.start();
    r.advance(200);
    return peak(r);
  };
  CHECK(run(false) >= 120);
  CHECK(run(true) <= 32);  // restarted every 24 ticks, a quarter of the way up
}

TEST(lfo_waits_for_the_transport) {
  Rig r;
  setUpLfo(r, LfoShape::Ramp, 0, 127);
  r.advance(96);
  CHECK(modCcs(r).empty());
}

TEST(env_stages_follow_the_tempo_grid) {
  Rig r;
  CcMod& mod = setUpEnv(r, 24, 24, 50, 24);
  mod.high = 100;
  addNote(r, 250);  // a 60 tick note on a 24 tick step
  r.start();
  r.advance(120);
  CHECK_EQ(ccAt(r, 0), 0);
  CHECK_EQ(ccAt(r, 12), 50);
  CHECK_EQ(ccAt(r, 24), 100);
  CHECK_EQ(ccAt(r, 36), 75);
  CHECK_EQ(ccAt(r, 48), 50);
  CHECK_EQ(ccAt(r, 60), 50);
  CHECK_EQ(ccAt(r, 72), 25);
  CHECK_EQ(ccAt(r, 84), 0);
  CHECK_EQ(ccAt(r, 120), 0);
}

TEST(env_cc_reaches_the_synth_before_its_note) {
  Rig r;
  setUpEnv(r, 0, 96, 0, 0);
  addNote(r, 100);
  r.start();
  int ccIndex = -1;
  int noteIndex = -1;
  for (size_t i = 0; i < r.out.log.size(); ++i) {
    const Event& e = r.out.log[i].event;
    if (ccIndex < 0 && e.type() == midi::kControlChange) ccIndex = static_cast<int>(i);
    if (noteIndex < 0 && e.isNoteOn()) noteIndex = static_cast<int>(i);
  }
  CHECK(ccIndex >= 0 && noteIndex >= 0);
  CHECK(ccIndex < noteIndex);
  CHECK_EQ(r.out.log[static_cast<size_t>(ccIndex)].event.d2, 127);
}

TEST(env_counts_a_chord_once_and_each_ratchet_separately) {
  Rig r;
  setUpEnv(r, 0, 2, 0, 0);
  addNote(r, 50).ratchet = 2;
  r.project->toggleNote(0, 0, 0, 64);
  r.project->toggleNote(0, 0, 0, 67);
  r.start();
  r.advance(24);
  CHECK_EQ(countValue(r, 127), 2);
}

TEST(env_note_trigger_fires_on_every_note_but_legato_only_from_silence) {
  const auto run = [](EnvTrigger trigger) {
    Rig r;
    setUpEnv(r, 0, 24, 50, 24).env.trigger = trigger;
    r.seq->liveNoteOn(60, 100);
    r.advance(48);
    r.seq->liveNoteOn(64, 100);
    r.advance(48);
    const int peaks = countValue(r, 127);
    r.seq->liveNoteOff(60);
    r.advance(48);
    const int sustained = ccAt(r, r.out.tickNow);
    r.seq->liveNoteOff(64);
    r.advance(48);
    CHECK_EQ(sustained, 64);  // one of the two notes is still held
    CHECK_EQ(ccAt(r, r.out.tickNow), 0);
    r.seq->liveNoteOn(60, 100);
    r.advance(4);
    CHECK_EQ(countValue(r, 127), peaks + 1);  // silent again, so both modes fire
    return peaks;
  };
  CHECK_EQ(run(EnvTrigger::Note), 2);
  CHECK_EQ(run(EnvTrigger::Legato), 1);
}

TEST(env_retrigger_rises_from_the_current_level) {
  Rig r;
  setUpEnv(r, 48, 96, 100, 0);
  r.seq->liveNoteOn(60, 100);
  r.advance(24);
  const int before = ccAt(r, r.out.tickNow);
  CHECK(before > 40);
  r.seq->liveNoteOn(64, 100);
  r.advance(50);  // updates land on even ticks, and the attack ends on tick 72
  int last = -1;
  for (const Logged& l : modCcs(r)) {
    CHECK(l.event.d2 >= last);  // no drop back to the floor
    last = l.event.d2;
  }
  CHECK_EQ(last, 127);
}

TEST(env_one_shot_outlives_a_short_note) {
  const auto run = [](bool oneShot) {
    Rig r;
    setUpEnv(r, 24, 24, 100, 24).env.oneShot = oneShot;
    addNote(r, 10);  // 2 ticks long
    r.start();
    r.advance(90);
    CHECK_EQ(ccAt(r, 90), 0);  // sustain doesn't hold it open either way
    return peak(r);
  };
  CHECK_EQ(run(true), 127);
  CHECK(run(false) < 30);
}

TEST(env_pattern_trigger_needs_no_notes) {
  Rig r;
  setUpEnv(r, 0, 24, 100, 0).env.trigger = EnvTrigger::Pattern;
  r.project->patternTicks[0] = 96;
  r.start();
  r.advance(200);
  std::vector<uint32_t> peaks;
  for (const Logged& l : modCcs(r)) {
    if (l.event.d2 == 127) peaks.push_back(l.tick);
  }
  CHECK_EQ(peaks.size(), 3);
  CHECK_EQ(peaks[0], 0);
  CHECK_EQ(peaks[1], 96);
  CHECK_EQ(peaks[2], 192);
  CHECK_EQ(ccAt(r, 90), 0);  // releases without a gate to hold it at sustain
}

TEST(env_inverts_when_low_is_above_high) {
  Rig r;
  CcMod& mod = setUpEnv(r, 0, 24, 0, 0);
  mod.low = 127;
  mod.high = 0;
  addNote(r, 50);
  r.start();
  r.advance(48);
  CHECK_EQ(ccAt(r, 0), 0);
  CHECK_EQ(ccAt(r, 48), 127);
}

TEST(mod_channel_can_differ_from_the_track) {
  Rig r;
  setUpEnv(r, 0, 24, 0, 0).channel = 9;
  r.project->tracks[0].channel = 2;
  addNote(r, 50);
  r.start();
  r.advance(48);
  CHECK(!modCcs(r).empty());
  for (const Logged& l : modCcs(r)) CHECK_EQ(l.event.channel(), 9);
  for (const Logged& l : r.out.noteOns()) CHECK_EQ(l.event.channel(), 2);
}

TEST(idle_env_sends_nothing) {
  Rig r;
  setUpEnv(r, 0, 24, 50, 24);
  r.advance(100);
  r.start();
  r.advance(100);
  CHECK(modCcs(r).empty());
}

TEST(stop_returns_a_running_env_to_rest) {
  Rig r;
  CcMod& mod = setUpEnv(r, 0, 24, 100, 96);
  mod.low = 10;
  addNote(r, 250);
  r.start();
  r.advance(10);
  CHECK_EQ(ccAt(r, 10), 127);
  r.seq->stop();
  const auto sent = modCcs(r);
  CHECK_EQ(sent.back().event.d2, 10);
  r.advance(200);
  CHECK_EQ(modCcs(r).size(), sent.size());
}

TEST(muted_track_stops_its_mods) {
  Rig r;
  setUpLfo(r, LfoShape::Ramp, 0, 127);
  r.project->tracks[3].muted = true;
  CcMod& env = setUpEnv(r, 0, 96, 100, 96);
  r.project->tracks[0].mods[0].cc = kModCc + 1;
  r.seq->setLiveTrack(0);
  r.start();
  r.seq->liveNoteOn(60, 100);
  r.advance(10);
  CHECK(modCcs(r).empty());  // the LFO on track 3

  const auto envCcs = [&] { return modCcs(r, env.cc); };
  CHECK_EQ(envCcs().back().event.d2, 127);
  r.project->tracks[0].muted = true;
  r.advance(2);
  CHECK_EQ(envCcs().back().event.d2, 0);  // left parked, not stuck high
  const size_t sent = envCcs().size();
  r.seq->liveNoteOn(64, 100);
  r.advance(10);
  CHECK_EQ(envCcs().size(), sent);
}

TEST(env_gate_follows_the_track_the_note_started_on) {
  Rig r;
  CcMod& mod = r.project->tracks[1].mods[0];
  mod.source = ModSource::Envelope;
  mod.cc = kModCc;
  mod.env.sustain = 100;
  mod.env.releaseTicks = 0;
  r.seq->setLiveTrack(1);
  r.seq->liveNoteOn(60, 100);
  r.advance(4);
  CHECK_EQ(ccAt(r, r.out.tickNow), 127);
  r.seq->setLiveTrack(2);
  r.seq->liveNoteOff(60);
  r.advance(4);
  CHECK_EQ(ccAt(r, r.out.tickNow), 0);
}

TEST(env_fires_when_a_late_note_actually_sounds) {
  Rig r;
  setUpEnv(r, 0, 2, 0, 0);
  r.project->tracks[0].fx.echoRepeats = 1;
  r.project->tracks[0].fx.echoTicks = 30;
  addNote(r, 50);
  r.start();
  r.advance(40);
  std::vector<uint32_t> peaks;
  for (const Logged& l : modCcs(r)) {
    if (l.event.d2 == 127) peaks.push_back(l.tick);
  }
  CHECK_EQ(peaks.size(), 2);
  CHECK_EQ(peaks[0], 0);
  CHECK_EQ(peaks[1], 30);
}

TEST(env_follows_an_external_clock) {
  Rig r;
  CcMod& mod = setUpEnv(r, 24, 96, 100, 0);
  mod.high = 100;
  r.seq->setClockSource(ClockSource::External);
  r.seq->liveNoteOn(60, 100);
  r.out.tickNow = 0;
  for (int clock = 0; clock < 3; ++clock) r.seq->handleMidi(Event::realtime(midi::kClock));
  CHECK_EQ(modCcs(r).back().event.d2, 42);  // ticks 0-11 ran, so last updated 10/24 up
}

TEST(mod_output_is_capped_without_starving_any_mod) {
  Rig r;
  for (uint8_t t = 0; t < kTracks; ++t) {
    for (uint8_t m = 0; m < kCcMods; ++m) {
      CcMod& mod = r.project->tracks[t].mods[m];
      mod.source = ModSource::Lfo;
      mod.cc = static_cast<uint8_t>(t * kCcMods + m);
      mod.lfo.shape = LfoShape::Ramp;
      mod.lfo.periodTicks = 48;
    }
  }
  r.start();
  r.advance(960);
  std::vector<int> perTick(961 + 1, 0);
  std::vector<int> perMod(kTracks * kCcMods, 0);
  for (const Logged& l : r.out.log) {
    if (l.event.type() != midi::kControlChange) continue;
    ++perTick[l.tick];
    ++perMod[l.event.d1];
  }
  for (int n : perTick) CHECK(n <= 4);
  for (int n : perMod) CHECK(n >= 20);
  CHECK_EQ(r.out.count(midi::kClock), 960 / 4 + 1);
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
      case 13: {
        CcMod& mod = t.mods[pick(kCcMods)];
        mod.source = static_cast<ModSource>(pick(3));
        mod.cc = static_cast<uint8_t>(pick(128));
        mod.low = static_cast<uint8_t>(pick(128));
        mod.high = static_cast<uint8_t>(pick(128));
        mod.channel = static_cast<int8_t>(pick(17) - 1);
        mod.lfo.shape = static_cast<LfoShape>(pick(7));
        mod.lfo.periodTicks = static_cast<uint16_t>(pick(400));  // includes 0
        mod.lfo.phase = static_cast<uint8_t>(pick(256));
        mod.lfo.retrigger = pick(2) == 0;
        mod.env.trigger = static_cast<EnvTrigger>(pick(3));
        mod.env.oneShot = pick(2) == 0;
        mod.env.attackTicks = static_cast<uint16_t>(pick(100));
        mod.env.decayTicks = static_cast<uint16_t>(pick(100));
        mod.env.sustain = static_cast<uint8_t>(pick(256));
        mod.env.releaseTicks = static_cast<uint16_t>(pick(100));
        break;
      }
      default:
        break;
    }
    r.advance(pick(12));
  }
  r.seq->stop();
  CHECK_EQ(r.out.soundingCount(), 0);
  const size_t sent = r.out.log.size();
  r.advance(1000);  // nothing is left running once stopped
  CHECK_EQ(r.out.log.size(), sent);
  for (const Logged& l : r.out.log) {
    if (l.event.type() == midi::kControlChange) CHECK(l.event.d2 <= 127);
  }
}

// Together with the synth's budget this leaves the rest of internal RAM for
// display, USB and task stacks. Only one mode runs at a time, so these don't add
// up, but saved projects need to fit in memory alongside either.
TEST(sequencer_fits_ram_budget) {
  CHECK(sizeof(Project) <= 40 * 1024);
  CHECK(sizeof(Sequencer) <= 8 * 1024);
}

// ---- The board's motion

namespace {

CcMod& setUpMotion(Rig& r, MotionAxis axis) {
  CcMod& mod = r.project->tracks[1].mods[0];
  mod.source = ModSource::Motion;
  mod.cc = kModCc;
  mod.motion.axis = axis;
  return mod;
}

}  // namespace

TEST(motion_sends_tilt_while_stopped_and_only_on_change) {
  Rig r;
  setUpMotion(r, MotionAxis::TiltX);
  r.seq->setMotion(0.0f, 0.0f, 0.0f, 0);
  r.advance(20);
  // Level is the middle of the range, sent once.
  CHECK_EQ(countValue(r, 64), 1);
  CHECK_EQ(modCcs(r).size(), 1u);
  r.advance(40);
  CHECK_EQ(modCcs(r).size(), 1u);  // held still: nothing more
  r.seq->setMotion(1.0f, 0.0f, 0.0f, 0);
  r.advance(4);
  CHECK_EQ(ccAt(r, 1000000), 127);
  r.seq->setMotion(-1.0f, 0.5f, 0.0f, 0);
  r.advance(4);
  CHECK_EQ(ccAt(r, 1000000), 0);
}

TEST(motion_follows_its_axis_and_range) {
  Rig r;
  CcMod& mod = setUpMotion(r, MotionAxis::TiltY);
  mod.low = 100;  // inverted
  mod.high = 20;
  r.seq->setMotion(1.0f, 1.0f, 0.0f, 0);
  r.advance(4);
  CHECK_EQ(ccAt(r, 1000000), 20);
  mod.motion.axis = MotionAxis::Shake;
  r.seq->setMotion(1.0f, 1.0f, 0.5f, 0);
  r.advance(4);
  CHECK_EQ(ccAt(r, 1000000), 60);
}

TEST(reset_mods_sends_the_same_value_again) {
  Rig r;
  setUpMotion(r, MotionAxis::TiltX);
  r.seq->setMotion(0.0f, 0.0f, 0.0f, 0);
  r.advance(20);
  CHECK_EQ(modCcs(r).size(), 1u);
  r.seq->resetMods();
  CHECK_EQ(r.seq->modValue(1, 0), -1);
  r.advance(20);
  CHECK_EQ(countValue(r, 64), 2);
}

TEST(motion_on_a_muted_track_is_quiet) {
  Rig r;
  setUpMotion(r, MotionAxis::TiltX);
  r.project->tracks[1].muted = true;
  r.seq->setMotion(0.7f, 0.0f, 0.0f, 0);
  r.advance(20);
  CHECK(modCcs(r).empty());
}

TEST(a_shake_fires_shake_envelopes) {
  Rig r;
  CcMod& mod = setUpEnv(r, 0, 24, 0, 24);
  mod.env.trigger = EnvTrigger::Shake;
  r.seq->setMotion(0.0f, 0.0f, 0.0f, 5);  // where the count was at start-up: no shake
  r.advance(30);
  CHECK(modCcs(r).empty());
  r.seq->setMotion(0.0f, 0.0f, 1.0f, 6);
  r.advance(2);
  CHECK_EQ(peak(r), 127);  // straight up, attack 0, transport stopped
  // It runs through decay and release with no notes holding it, as a pattern one does.
  r.advance(80);
  CHECK_EQ(ccAt(r, 1000000), 0);
  // Every note doesn't fire it.
  const size_t sent = modCcs(r).size();
  addNote(r, 10);
  r.start();
  r.advance(20);
  CHECK_EQ(modCcs(r).size(), sent);
}

// ---- Solo, swing, copying patterns and bipolar modulators ----

TEST(solo_plays_only_soloed_tracks) {
  Rig r;
  r.project->toggleNote(0, 0, 0, 60);
  r.project->toggleNote(0, 1, 0, 62);
  r.project->toggleNote(0, 2, 0, 64);
  r.project->tracks[1].solo = true;
  r.project->tracks[2].solo = true;
  r.project->tracks[2].muted = true;  // mute wins over solo
  r.start();
  r.advance(30);
  CHECK(sameNotes(notesOf(r.out.noteOns()), {62}));
  CHECK(r.project->silenced(0));
  CHECK(!r.project->silenced(1));
  CHECK(r.project->silenced(2));
}

TEST(solo_on_a_track_quiets_other_tracks_mods) {
  Rig r;
  setUpLfo(r, LfoShape::Ramp, 0, 127);  // on track 3
  r.project->tracks[0].solo = true;
  r.start();
  r.advance(20);
  CHECK(modCcs(r).empty());
  r.project->tracks[0].solo = false;
  r.advance(20);
  CHECK(!modCcs(r).empty());
}

TEST(swing_delays_every_second_step) {
  Rig r;
  for (uint8_t i = 0; i < 4; ++i) r.project->toggleNote(0, 0, i, static_cast<uint8_t>(60 + i));
  r.project->swing = 75;  // half a 16th: 12 ticks
  r.start();
  r.advance(120);
  const auto ons = r.out.noteOns();
  CHECK_EQ(ons.size(), 4);
  CHECK_EQ(ons[0].tick, 0);
  CHECK_EQ(ons[1].tick, 24 + 12);
  CHECK_EQ(ons[2].tick, 48);
  CHECK_EQ(ons[3].tick, 72 + 12);
  CHECK_EQ(r.out.soundingCount(), 0);
}

TEST(swing_follows_the_step_size) {
  Rig r;
  r.project->tracks[0].stepTicks = 48;  // 8ths
  r.project->toggleNote(0, 0, 1, 60);
  r.project->swing = 60;  // a fifth of a half step: 48 * 10 / 50
  r.start();
  r.advance(100);
  const auto ons = r.out.noteOns();
  CHECK_EQ(ons.size(), 1);
  CHECK_EQ(ons[0].tick, 48 + 9);
}

TEST(swing_moves_an_arp_with_its_step) {
  Rig r;
  r.project->tracks[0].arp.mode = ArpMode::Up;
  r.project->tracks[0].arp.rateTicks = 6;
  r.project->toggleNote(0, 0, 1, 60);
  r.project->swing = 75;
  r.start();
  r.advance(60);
  const auto ons = r.out.noteOns();
  CHECK(!ons.empty());
  if (!ons.empty()) CHECK_EQ(ons[0].tick, 24 + 12);
}

TEST(copy_pattern_copies_steps_lengths_and_bars) {
  std::unique_ptr<Project> owned = std::make_unique<Project>();
  Project& p = *owned;
  p.toggleNote(2, 0, 0, 60);
  p.toggleNote(2, 5, 31, 72);
  p.steps.find(2, 5, 31)->velocity = 33;
  p.lengths[2][5] = 32;
  p.patternTicks[2] = kPpqn * 8;
  p.toggleNote(7, 1, 3, 50);  // replaced
  CHECK(p.copyPattern(2, 7));
  CHECK(p.steps.find(7, 1, 3) == nullptr);
  CHECK(p.steps.find(7, 0, 0) != nullptr);
  CHECK_EQ(p.steps.find(7, 5, 31)->velocity, 33);
  CHECK_EQ(p.lengths[7][5], 32);
  CHECK_EQ(p.patternTicks[7], kPpqn * 8);
  CHECK_EQ(p.steps.countPattern(2), 2);
  CHECK_EQ(p.steps.countPattern(7), 2);
}

TEST(copy_pattern_refuses_when_the_pool_is_full) {
  std::unique_ptr<Project> p = std::make_unique<Project>();
  // Fill pattern 0 and enough of the rest that a second copy of pattern 0 can't fit.
  for (uint8_t t = 0; t < kTracks; ++t) {
    for (uint8_t i = 0; i < kMaxSteps; ++i) p->toggleNote(0, t, i, 60);
  }
  for (uint8_t pat = 1; p->steps.size() < kStepPoolSize; ++pat) {
    for (uint8_t t = 0; t < kTracks && p->steps.size() < kStepPoolSize; ++t) {
      for (uint8_t i = 0; i < kMaxSteps && p->steps.size() < kStepPoolSize; ++i) {
        p->toggleNote(pat, t, i, 61);
      }
    }
  }
  p->steps.erase(1, 0, 0);
  const int before = p->steps.size();
  CHECK(!p->copyPattern(0, 15));  // 15 is empty, and there are 512 to find room for
  CHECK_EQ(p->steps.size(), before);
  CHECK(p->copyPattern(0, 1));  // over a full pattern of its own size, it fits
  CHECK_EQ(p->steps.countPattern(1), kTracks * kMaxSteps);
}

TEST(bipolar_swings_around_the_centre) {
  Rig r;
  CcMod& mod = setUpLfo(r, LfoShape::Triangle, 0, 0);
  mod.bipolar = true;
  mod.low = 64;  // the centre
  mod.depth = 20;
  r.start();
  r.advance(96 * 2);
  int lo = 127, hi = 0;
  for (const Logged& l : modCcs(r)) {
    lo = std::min<int>(lo, l.event.d2);
    hi = std::max<int>(hi, l.event.d2);
  }
  CHECK_EQ(lo, 44);
  CHECK_EQ(hi, 84);
}

TEST(bipolar_clips_at_the_ends_and_inverts_with_negative_depth) {
  CcMod m;
  m.bipolar = true;
  m.low = 120;
  m.depth = 20;
  CHECK_EQ(m.valueAt(0.0f), 100);
  CHECK_EQ(m.valueAt(1.0f), 127);
  m.depth = -20;
  CHECK_EQ(m.valueAt(0.0f), 127);
  CHECK_EQ(m.valueAt(1.0f), 100);
  m.low = 5;
  CHECK_EQ(m.valueAt(1.0f), 0);
}

TEST(switching_polarity_keeps_the_sweep) {
  CcMod m;
  m.low = 20;
  m.high = 100;
  m.setBipolar(true);
  CHECK_EQ(m.low, 60);
  CHECK_EQ(m.depth, 40);
  CHECK_EQ(m.valueAt(0.0f), 20);
  CHECK_EQ(m.valueAt(1.0f), 100);
  m.depth = -30;
  m.setBipolar(false);
  CHECK_EQ(m.low, 90);
  CHECK_EQ(m.high, 30);
  CHECK(!m.bipolar);
  m.low = 100;
  m.high = 10;  // inverted
  m.setBipolar(true);
  CHECK_EQ(m.depth, -45);
  CHECK_EQ(m.valueAt(0.0f), 100);
}

TEST(mod_solo_quiets_the_other_mods) {
  Rig r;
  setUpLfo(r, LfoShape::Ramp, 0, 127);  // track 3, mod 1
  CcMod& other = r.project->tracks[0].mods[2];
  other.source = ModSource::Lfo;
  other.cc = kModCc + 1;
  other.lfo.periodTicks = 96;
  other.solo = true;
  r.start();
  r.advance(40);
  CHECK(modCcs(r).empty());
  CHECK(!modCcs(r, kModCc + 1).empty());
}
