// Clackputer's looper: recording, tempo and lengths, quantize, undo, playing back, MIDI.
#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

#include "../tools/clack_rig.h"
#include "test.h"

using namespace clack;

namespace {

constexpr int64_t kSecond = kSampleRate;

std::unique_ptr<ClackRig> rig() { return std::make_unique<ClackRig>(); }

bool near(int64_t a, int64_t b, int64_t within = kBlockFrames) { return std::llabs(a - b) <= within; }

// Whether the loop was heard at each of `at`, in order, and nowhere else.
void checkHeard(ClackRig& r, int loop, const std::vector<int64_t>& at, int64_t within = kBlockFrames) {
  CHECK_EQ(r.heard[loop].size(), at.size());
  for (size_t i = 0; i < at.size() && i < r.heard[loop].size(); ++i) {
    if (!near(r.heard[loop][i], at[i], within)) {
      std::printf("  hit %zu: heard at %lld, not %lld\n", i, static_cast<long long>(r.heard[loop][i]),
                  static_cast<long long>(at[i]));
    }
    CHECK(near(r.heard[loop][i], at[i], within));
  }
}

// Two seconds, four hits half a second apart: four beats at 120.
void playFirstLoop(ClackRig& r, int64_t from = kSecond) {
  r.tap(from - 8000, 0);
  for (int i = 0; i < 4; ++i) r.hit(from + i * kSecond / 2, i % 2 ? 'a' : 'z');
  r.tap(from + 2 * kSecond, 0);
}

}  // namespace

TEST(clack_the_first_loop_sets_the_tempo_and_repeats_what_was_played) {
  auto r = rig();
  CHECK(!r->looper.hasTempo());
  r->tap(1000, 0);
  CHECK(r->looper.state(0) == LoopState::Empty);  // shown from the next block
  r->block();
  CHECK(r->looper.state(0) == LoopState::Armed);
  playFirstLoop(*r);
  // Tapped once to arm and again by playFirstLoop, which disarmed it.
  CHECK(!r->looper.hasTempo());

  r = rig();
  playFirstLoop(*r);
  r->until(5 * kSecond - 1000);
  CHECK(r->looper.state(0) == LoopState::Playing);
  CHECK(r->looper.hasTempo());
  CHECK(std::abs(r->params.get(SongParam::Tempo) - 12000) <= 1);
  CHECK_EQ(r->looper.length(0), 4 * kTicksPerBeat);
  checkHeard(*r, 0, {3 * kSecond, 3 * kSecond + 16000, 4 * kSecond, 4 * kSecond + 16000});
  CHECK_EQ(r->looper.hitCount(), 4);
}

TEST(clack_a_first_loops_tempo_is_always_between_80_and_160) {
  for (int64_t length : {13000, 20000, 30001, 47000, 64001, 100003, 200000, 700000, 1400000}) {
    auto r = rig();
    r->tap(100, 0);
    r->hit(1000, 'z');
    r->hit(1000 + length / 2, 'a', 640);
    r->tap(1000 + length, 0);
    r->until(1000 + length * 3 + 500);
    const int tempo = r->params.get(SongParam::Tempo);
    CHECK(tempo >= 8000 - 1 && tempo <= 16000 + 1);
    // Whatever the tempo, it lasts exactly what was played.
    checkHeard(*r, 0, {1000 + length, 1000 + length * 3 / 2, 1000 + length * 2,
                       1000 + length * 5 / 2, 1000 + length * 3}, 130);
  }
}

TEST(clack_a_first_loop_that_goes_on_too_long_closes_itself) {
  auto r = rig();
  r->tap(100, 0);
  r->hit(1000, 'z');
  r->until(50 * kSecond);
  CHECK(r->looper.state(0) == LoopState::Playing);
  CHECK_EQ(r->looper.length(0), 64 * kTicksPerBeat);
}

TEST(clack_a_bounced_key_doesnt_close_a_loop) {
  auto r = rig();
  r->tap(100, 0);
  r->hit(1000, 'z', 200);
  r->tap(2000, 0);
  r->block();
  CHECK(r->looper.state(0) == LoopState::Recording);
  // And stopping that soon leaves nothing behind.
  r->send(3000, Command::PlayStop);
  r->block();
  CHECK(r->looper.state(0) == LoopState::Empty);
  CHECK_EQ(r->looper.hitCount(), 0);
  CHECK(!r->looper.playing());
}

TEST(clack_later_loops_fit_the_first) {
  struct Case {
    int64_t played;
    int beats;
  };
  // Of a two second, four beat first loop.
  for (const Case& c : {Case{kSecond * 9 / 10, 2}, Case{kSecond * 19 / 10, 4}, Case{kSecond * 23 / 10, 4},
                        Case{kSecond * 41 / 10, 8}, Case{kSecond * 79 / 10, 16}, Case{kSecond * 20, 16}}) {
    auto r = rig();
    playFirstLoop(*r);
    const int64_t from = 5 * kSecond;
    r->tap(from - 9000, 1);
    r->hit(from + 100, 'q');
    r->tap(from + 100 + c.played, 1);
    r->until(from + 100 + c.played + 1000);
    CHECK_EQ(r->looper.length(1), c.beats * kTicksPerBeat);
    r->heard[1].clear();
    const int64_t length = c.beats * kSecond / 2;
    int64_t next = from + 100;
    while (next < r->frame) next += length;
    r->until(next + length + 200);
    checkHeard(*r, 1, {next, next + length}, 100);
  }
}

TEST(clack_a_free_loop_keeps_its_length_and_never_drifts) {
  auto r = rig();
  playFirstLoop(*r);
  r->params.set(1, LoopParam::Length, static_cast<int>(LengthMode::Free));
  const int64_t from = 5 * kSecond, length = 44100;
  r->tap(from - 9000, 1);
  r->hit(from, 'q');
  r->tap(from + length, 1);
  r->heard[0].clear();
  r->until(from + length * 400 + 500);
  // Its length to the nearest tick is what repeats, 400 times over, and the first loop is
  // still where it started.
  const int ticks = r->looper.length(1);
  const double each = ticks * 32000.0 * 60.0 / (960.0 * r->params.get(SongParam::Tempo) / 100.0);
  CHECK(std::fabs(each - static_cast<double>(length)) < 20.0);
  const int64_t last = r->heard[1].back();
  CHECK(near(last, from + static_cast<int64_t>(each * 400), 100));
  const double beat = 32000.0 * 60.0 / (r->params.get(SongParam::Tempo) / 100.0);
  const double turns = static_cast<double>(r->heard[0].back() - kSecond) / beat;
  CHECK(std::fabs(turns - std::round(turns)) < 0.01);
}

TEST(clack_a_hit_lands_where_it_was_played_however_late_its_noticed) {
  auto r = rig();
  playFirstLoop(*r);
  r->tap(5 * kSecond + 100, 0);  // overdub
  r->until(5 * kSecond + 9000);
  Command c;
  c.type = Command::PadOn;
  c.index = static_cast<uint8_t>(padForKey('p'));
  c.value = 100;
  r->looper.command(c, 1500);
  const int64_t played = r->frame - 1500;
  r->strikes[0] = r->looper.strikes(0);
  r->heard[0].clear();
  r->until(played + 2 * kSecond + 100);
  // The four that were there, and this one a turn later, and not also straight away.
  CHECK_EQ(r->heard[0].size(), 5);
  CHECK(near(r->heard[0].back(), played + 2 * kSecond));
}

TEST(clack_overdubs_add_and_undo_takes_off_a_turn_at_a_time) {
  auto r = rig();
  playFirstLoop(*r);                 // turns start at 1, 3, 5, 7... seconds
  r->tap(5 * kSecond + 100, 0);
  r->block();
  CHECK(r->looper.state(0) == LoopState::Overdub);
  r->hit(5 * kSecond + 8000, 'q');
  r->hit(7 * kSecond + 8000 + 4000, 'w');  // the next time round
  r->hit(7 * kSecond + 8000 + 20000, 'w');
  r->tap(9 * kSecond + 100, 0);
  r->block();
  CHECK(r->looper.state(0) == LoopState::Playing);
  CHECK_EQ(r->looper.hitCount(), 7);
  r->send(r->frame, Command::Undo);
  r->block();
  CHECK_EQ(r->looper.hitCount(), 5);
  r->send(r->frame, Command::Undo);
  r->block();
  CHECK_EQ(r->looper.hitCount(), 4);
  CHECK(r->looper.state(0) == LoopState::Playing);
  // The last one is the recording itself, and the tempo goes with it.
  r->send(r->frame, Command::Undo);
  r->block();
  CHECK_EQ(r->looper.hitCount(), 0);
  CHECK(r->looper.state(0) == LoopState::Empty);
  CHECK(!r->looper.hasTempo());
  CHECK(!r->looper.playing());
}

TEST(clack_a_cleared_loop_comes_back_with_undo_until_its_recorded_over) {
  auto r = rig();
  playFirstLoop(*r);
  r->until(5 * kSecond + 1000);
  r->send(r->frame, Command::Clear);
  r->block();
  CHECK(r->looper.state(0) == LoopState::Empty);
  CHECK(!r->looper.playing());
  r->heard[0].clear();
  r->send(6 * kSecond, Command::Undo);
  r->block();
  CHECK(r->looper.state(0) == LoopState::Playing);
  CHECK(r->looper.playing());
  CHECK_EQ(r->looper.hitCount(), 4);
  r->until(8 * kSecond - 1000);
  CHECK_EQ(r->heard[0].size(), 4);
  r->send(r->frame, Command::Clear);
  r->tap(r->frame + 1000, 0);
  r->hit(r->frame + 1000, 'q');
  r->tap(r->frame + kSecond, 0);
  r->block();
  CHECK_EQ(r->looper.hitCount(), 1);
}

TEST(clack_quantize_moves_hits_to_the_grid_and_plays_none_twice) {
  auto r = rig();
  playFirstLoop(*r);
  r->params.set(SongParam::Quantize, 1);
  r->params.set(SongParam::Grid, 1);  // eighths: 8,000 frames
  const int64_t from = 5 * kSecond;
  r->tap(from + 100, 0);
  // Early, so it's moved to just ahead of the playhead, where it mustn't sound again.
  r->hit(from + 8000 - 1500, 'q', 640);
  r->hit(from + 24000 + 1200, 'w', 640);  // late
  r->hit(from + 24000 + 1900, 'w', 640);  // and one more on the same step
  r->tap(from + 40000, 0);
  r->heard[0].clear();
  r->until(from + 2 * kSecond - 1000);
  checkHeard(*r, 0, {from + 48000});
  r->heard[0].clear();
  r->until(from + 4 * kSecond - 1000);
  const int64_t n = from + 2 * kSecond;
  checkHeard(*r, 0, {n, n + 8000, n + 16000, n + 24000, n + 32000, n + 48000});
}

TEST(clack_an_early_hit_moved_ahead_isnt_heard_twice) {
  auto r = rig();
  playFirstLoop(*r);
  r->params.set(SongParam::Quantize, 1);
  r->params.set(SongParam::Grid, 1);
  r->tap(5 * kSecond + 100, 0);
  r->hit(5 * kSecond + 8000 - 1500, 'q', 640);
  // The live hit's strike isn't counted, so anything at 8,000 would be a second one.
  for (int64_t at : r->heard[0]) CHECK(!near(at, 5 * kSecond + 8000, 200));
  r->until(5 * kSecond + 12000);
  for (int64_t at : r->heard[0]) CHECK(!near(at, 5 * kSecond + 8000, 200));
  r->until(7 * kSecond + 12000);
  CHECK(near(r->heard[0].back(), 7 * kSecond + 8000));
}

TEST(clack_the_first_loop_is_quantized_once_its_closed) {
  auto r = rig();
  r->params.set(SongParam::Quantize, 1);
  r->params.set(SongParam::Grid, 1);
  r->tap(100, 0);
  r->hit(kSecond, 'z', 640);
  r->hit(kSecond + 16900, 'a', 640);
  r->hit(kSecond + 31200, 'z', 640);
  r->hit(3 * kSecond - 900, 'q', 640);  // belongs on the next turn's first beat
  r->tap(3 * kSecond, 0);
  r->until(7 * kSecond - 1000);
  const int64_t a = 3 * kSecond, b = 5 * kSecond;
  // The last one was heard live just before, so only the first of its two is missing.
  checkHeard(*r, 0, {a, a + 16000, a + 32000, b, b, b + 16000, b + 32000}, 100);
}

TEST(clack_a_loops_first_beat_plays_even_when_the_tap_is_noticed_late) {
  auto r = rig();
  r->tap(100, 0);
  r->hit(kSecond, 'z');
  r->until(2 * kSecond + 700);
  Command c;
  c.type = Command::Tap;
  c.index = 0;
  r->looper.command(c, 700);
  r->block();
  CHECK_EQ(r->heard[0].size(), 1);
}

TEST(clack_direction_and_speed_change_when_hits_are_heard) {
  const auto turn = [](Direction d, Speed s) {
    auto r = rig();
    r->tap(100, 0);
    r->hit(kSecond, 'z', 640);
    r->hit(kSecond + 8000, 'a', 640);
    r->tap(3 * kSecond, 0);
    r->until(r->frame + 1000);
    r->send(r->frame, Command::PlayStop);
    r->params.set(0, LoopParam::Direction, static_cast<int>(d));
    r->params.set(0, LoopParam::Speed, static_cast<int>(s));
    r->until(4 * kSecond);
    r->heard[0].clear();
    r->send(r->frame, Command::PlayStop);
    const int64_t start = r->frame;
    r->until(start + 4 * kSecond - 1000);
    std::vector<int64_t> at;
    for (int64_t h : r->heard[0]) at.push_back(h - start);
    return at;
  };
  const auto same = [](const std::vector<int64_t>& a, const std::vector<int64_t>& b) {
    CHECK_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) CHECK(near(a[i], b[i], 100));
  };
  same(turn(Direction::Forward, Speed::Normal), {0, 8000, 64000, 72000});
  same(turn(Direction::Backward, Speed::Normal), {0, 56000, 64000, 120000});
  same(turn(Direction::PingPong, Speed::Normal), {0, 8000, 120000});
  same(turn(Direction::Forward, Speed::Double), {0, 4000, 32000, 36000, 64000, 68000, 96000, 100000});
  same(turn(Direction::Forward, Speed::Half), {0, 16000});
}

TEST(clack_chance_thins_a_loop_and_mute_and_solo_silence_it) {
  auto r = rig();
  playFirstLoop(*r);
  r->params.set(0, LoopParam::Chance, 25);
  r->heard[0].clear();
  r->until(r->frame + 400 * kSecond);
  const size_t heard = r->heard[0].size();  // of 800
  CHECK(heard > 140 && heard < 260);
  r->params.set(0, LoopParam::Chance, 100);
  r->params.set(0, LoopParam::Mute, 1);
  r->heard[0].clear();
  r->until(r->frame + 4 * kSecond);
  CHECK_EQ(r->heard[0].size(), 0);
  r->params.set(0, LoopParam::Mute, 0);
  r->params.set(3, LoopParam::Solo, 1);
  r->until(r->frame + 4 * kSecond);
  CHECK_EQ(r->heard[0].size(), 0);
  r->params.set(0, LoopParam::Solo, 1);
  r->until(r->frame + 4 * kSecond);
  CHECK(r->heard[0].size() >= 7);
}

TEST(clack_a_tempo_set_by_hand_makes_loops_whole_bars) {
  auto r = rig();
  r->params.set(SongParam::TempoFrom, static_cast<int>(TempoFrom::Set));
  r->params.set(SongParam::Tempo, 12000);
  r->params.set(SongParam::Bars, 2);  // two bars: 4 seconds
  r->tap(100, 0);
  r->hit(kSecond, 'z', 640);
  r->hit(kSecond + 16000, 'a', 640);
  r->until(5 * kSecond - 200);
  CHECK(r->looper.state(0) == LoopState::Recording);
  r->until(5 * kSecond + 200);
  CHECK(r->looper.state(0) == LoopState::Playing);  // by itself
  CHECK_EQ(r->looper.length(0), 8 * kTicksPerBeat);
  r->until(9 * kSecond - 1000);
  checkHeard(*r, 0, {5 * kSecond, 5 * kSecond + 16000}, 100);
  // Closed by hand, it's the nearest number of bars.
  r->params.set(SongParam::Bars, 0);
  r->tap(9 * kSecond - 9000, 1);
  r->hit(9 * kSecond, 'q');
  r->tap(9 * kSecond + 67000, 1);
  r->until(r->frame + 300);
  CHECK_EQ(r->looper.length(1), 4 * kTicksPerBeat);
}

TEST(clack_the_metronome_sets_a_tempo_and_clicks_on_the_beat) {
  auto r = rig();
  r->keepAudio = true;
  r->params.set(SongParam::Metronome, 1);
  r->until(kSecond * 3);
  CHECK(r->looper.playing());
  CHECK_EQ(r->params.get(SongParam::TempoFrom), static_cast<int>(TempoFrom::Set));
  int clicks = 0;
  int64_t last = -100000;
  for (size_t n = 0; n < r->out.size(); ++n) {
    if (std::abs(r->out[n]) < 500) continue;
    if (static_cast<int64_t>(n) - last > 8000) {
      ++clicks;
      CHECK(near(static_cast<int64_t>(n) % 16000, 0, 20));
    }
    last = static_cast<int64_t>(n);
  }
  CHECK_EQ(clicks, 6);
  r->params.set(SongParam::Metronome, 0);
  r->block();
  CHECK(!r->looper.playing());
}

TEST(clack_tap_tempo) {
  auto r = rig();
  for (int i = 0; i < 5; ++i) r->send(1000 + i * 19200, Command::TapTempo);
  CHECK(std::abs(r->params.get(SongParam::Tempo) - 10000) <= 1);
  CHECK(r->looper.hasTempo() || (r->block(), r->looper.hasTempo()));
}

TEST(clack_rolls_repeat_on_the_grid_and_are_recorded) {
  auto r = rig();
  playFirstLoop(*r);
  const int64_t from = 5 * kSecond;
  r->tap(from + 100, 0);
  r->send(from + 6000, Command::RollOn, padForKey('q'), static_cast<int>(Roll::Sixteenths));
  r->heard[0].clear();
  r->send(from + 32500, Command::PadOff, padForKey('q'));
  // Sixteenths from 8,000 to 32,000, less the loop's own two.
  std::vector<int64_t> rolls;
  for (int i = 0; i < 7; ++i) rolls.push_back(from + 8000 + i * 4000);
  rolls.insert(rolls.begin() + 2, from + 16000);
  rolls.push_back(from + 32000);
  checkHeard(*r, 0, rolls, 100);
  CHECK_EQ(r->looper.hitCount(), 4 + 7);
  r->heard[0].clear();
  r->until(from + 2 * kSecond + 33000);
  // The loop's hit at 48,000, then the lot again, one of it on the turn's own first beat.
  CHECK_EQ(r->heard[0].size(), 1 + 1 + 9);
}

TEST(clack_changing_a_loops_kit_plays_the_same_hits_with_other_sounds) {
  auto r = rig();
  playFirstLoop(*r);
  r->keepAudio = true;
  r->until(5 * kSecond);
  r->out.clear();
  r->until(7 * kSecond);
  const std::vector<int16_t> before = r->out;
  r->params.set(0, LoopParam::Kit, 5);
  r->out.clear();
  r->until(9 * kSecond);
  CHECK_EQ(before.size(), r->out.size());
  CHECK(before != r->out);
  CHECK_EQ(r->looper.hitCount(), 4);
}

TEST(clack_releases_sound_when_keys_come_up_live_and_looped) {
  auto r = rig();
  r->keepAudio = true;
  const auto loudAt = [&](int64_t at) {
    int peak = 0;
    for (int64_t n = at - 200; n < at + 2000; ++n) peak = std::max(peak, std::abs(r->out[static_cast<size_t>(n)]));
    return peak > 300;
  };
  r->tap(100, 0);
  r->hit(kSecond, 'h', 20000);
  r->tap(3 * kSecond, 0);
  r->until(7 * kSecond);
  CHECK(loudAt(kSecond));
  CHECK(!loudAt(kSecond + 12000));
  CHECK(loudAt(kSecond + 20000));
  CHECK(loudAt(3 * kSecond));
  CHECK(!loudAt(3 * kSecond + 12000));
  CHECK(loudAt(3 * kSecond + 20000));
  r->params.set(0, LoopParam::Releases, 0);
  r->until(9 * kSecond);
  CHECK(loudAt(7 * kSecond));
  CHECK(!loudAt(7 * kSecond + 20000));
}

TEST(clack_notes_and_clock_go_out_when_theyre_on) {
  auto r = rig();
  playFirstLoop(*r);
  r->until(4 * kSecond);
  CHECK(r->sent.empty());
  r->params.set(SongParam::NotesOut, 1);
  r->params.set(SongParam::ClockOut, 1);
  r->until(5 * kSecond - 100);
  r->sent.clear();
  r->until(7 * kSecond - 100);
  int clocks = 0, on = 0, off = 0;
  for (const midi::Event& e : r->sent) {
    clocks += e.status == midi::kClock;
    on += e.isNoteOn();
    off += e.isNoteOff();
    if (e.isNoteOn()) {
      CHECK_EQ(e.channel(), 0);
      CHECK(e.d1 == 36 || e.d1 == 43);  // z and a
    }
  }
  CHECK_EQ(clocks, 96);
  CHECK_EQ(on, 4);
  CHECK_EQ(off, 4);
  r->sent.clear();
  r->send(r->frame, Command::PlayStop);
  r->block();
  CHECK(!r->sent.empty() && r->sent.back().status == midi::kStop);
}

TEST(clack_notes_in_play_the_pads) {
  auto r = rig();
  r->looper.midi(midi::Event::noteOn(9, 36, 100), 0);
  CHECK_EQ(r->looper.strikes(0), 1);
  r->looper.midi(midi::Event::noteOff(9, 36), 0);
  r->looper.midi(midi::Event::noteOn(9, 70, 100), 0);  // past the last pad
  CHECK_EQ(r->looper.strikes(0), 1);
  r->params.set(SongParam::NotesInChannel, 3);
  r->looper.midi(midi::Event::noteOn(9, 36, 100), 0);
  CHECK_EQ(r->looper.strikes(0), 1);
  r->looper.midi(midi::Event::noteOn(2, 36, 100), 0);
  CHECK_EQ(r->looper.strikes(0), 2);
  r->params.set(SongParam::NotesIn, 0);
  r->looper.midi(midi::Event::noteOn(2, 37, 100), 0);
  CHECK_EQ(r->looper.strikes(0), 2);
}

TEST(clack_follows_midi_clock_through_its_jitter) {
  auto r = rig();
  r->params.set(SongParam::TempoFrom, static_cast<int>(TempoFrom::Midi));
  r->params.set(SongParam::Bars, 1);
  // 100 BPM: a clock every 800 frames, each up to 1ms late.
  uint32_t random = 77;
  int64_t start = 0;
  int64_t clock = 0;
  const auto clocks = [&](int count) {
    for (int i = 0; i < count; ++i, ++clock) {
      const int64_t at = 8000 + clock * 800 + static_cast<int64_t>(nextRandom(random) % 32);
      r->until(at);
      if (at > r->frame) r->block();
      r->looper.midi(midi::Event::realtime(midi::kClock), static_cast<int>(r->frame - at));
    }
  };
  clocks(24);
  CHECK(std::abs(r->params.get(SongParam::Tempo) - 10000) < 150);
  CHECK(!r->looper.playing());
  r->tap(r->frame, 0);
  r->looper.midi(midi::Event::realtime(midi::kStart), 0);
  start = 8000 + clock * 800;
  clocks(3);
  CHECK(r->looper.playing());
  r->hit(start + 1700, 'z', 300);  // between two clocks
  clocks(96 * 20);
  CHECK(r->looper.state(0) == LoopState::Playing);
  CHECK_EQ(r->looper.length(0), 4 * kTicksPerBeat);
  // Twenty bars on, still where it was played against the clock.
  const int64_t bar = 96 * 800;
  const int64_t off = (r->heard[0].back() - start - 1700 + bar / 2) % bar - bar / 2;
  CHECK(std::llabs(off) < 200);
  r->looper.midi(midi::Event::realtime(midi::kStop), 0);
  r->block();
  CHECK(!r->looper.playing());
}

TEST(clack_a_jittery_midi_clock_gives_a_steady_tempo) {
  auto r = rig();
  r->params.set(SongParam::TempoFrom, static_cast<int>(TempoFrom::Midi));
  uint32_t random = 4242;
  float at = 8000.0f;
  int least = 0;
  int most = 0;
  // Each clock up to 1ms early or late, as over USB.
  const auto clocks = [&](int count, float gap, int skip) {
    least = 1000000;
    most = 0;
    for (int i = 0; i < count; ++i) {
      at += gap;
      const int64_t frame = static_cast<int64_t>(at) + static_cast<int64_t>(nextRandom(random) % 65) - 32;
      r->until(frame);
      if (frame > r->frame) r->block();
      r->looper.midi(midi::Event::realtime(midi::kClock), static_cast<int>(r->frame - frame));
      if (i < skip) continue;
      const int tempo = r->params.get(SongParam::Tempo);
      least = std::min(least, tempo);
      most = std::max(most, tempo);
    }
  };
  // 100 BPM, after a beat to find it.
  clocks(24 * 32, 800.0f, 24);
  CHECK(least >= 9975 && most <= 10025);
  // A small change is followed inside two beats, and held as well.
  clocks(24 * 16, 800.0f / 1.03f, 48);
  CHECK(least >= 10275 && most <= 10325);
}

TEST(clack_one_late_midi_clock_doesnt_change_the_tempo) {
  auto r = rig();
  r->params.set(SongParam::TempoFrom, static_cast<int>(TempoFrom::Midi));
  int64_t at = 8000;
  const auto clock = [&](int64_t gap) {
    at += gap;
    r->until(at);
    if (at > r->frame) r->block();
    r->looper.midi(midi::Event::realtime(midi::kClock), static_cast<int>(r->frame - at));
  };
  for (int i = 0; i < 48; ++i) clock(800);
  clock(1600);
  CHECK(std::abs(r->params.get(SongParam::Tempo) - 10000) < 50);
  for (int i = 0; i < 10; ++i) clock(800);
  CHECK(std::abs(r->params.get(SongParam::Tempo) - 10000) < 50);
  // Late, then the next one on time.
  clock(1060);
  clock(540);
  for (int i = 0; i < 4; ++i) clock(800);
  CHECK(std::abs(r->params.get(SongParam::Tempo) - 10000) < 50);
  // A real change is followed at once.
  for (int i = 0; i < 3; ++i) clock(533);
  CHECK(std::abs(r->params.get(SongParam::Tempo) - 15009) < 50);
}

TEST(clack_pitched_pads_play_the_last_sound_up_a_scale) {
  auto r = rig();
  r->params.set(SongParam::NotesOut, 1);
  r->hit(1000, 'l');
  r->params.set(SongParam::Pitched, 1);
  r->sent.clear();
  r->hit(5000, 's');  // one step up from a
  r->hit(9000, 'z');  // seven down
  r->block();
  std::vector<int> notes;
  for (const midi::Event& e : r->sent) {
    if (e.isNoteOn()) notes.push_back(e.d1);
  }
  CHECK_EQ(notes.size(), 2);
  CHECK_EQ(notes[0], 63);
  CHECK_EQ(notes[1], 60 - 17);
}

TEST(clack_a_full_loop_stops_taking_hits_and_nothing_breaks) {
  auto r = rig();
  playFirstLoop(*r);
  r->tap(5 * kSecond, 0);
  uint32_t random = 5;
  for (int i = 0; i < 2300; ++i) {
    r->hit(r->frame + 100, kPadKeys[nextRandom(random) % kPads], 65);
  }
  CHECK_EQ(r->looper.hitCount(), Looper::kMaxHits);
  for (int i = 0; i < 600 && r->looper.hitCount() > 0; ++i) {
    r->send(r->frame, Command::Undo);
    r->block();
  }
  CHECK_EQ(r->looper.hitCount(), 0);
}

TEST(clack_anything_played_in_any_order_leaves_it_working) {
  // Random keys, taps and settings, with held keys across all of them.
  auto r = rig();
  uint32_t random = 991;
  for (int i = 0; i < 30000; ++i) {
    r->until(r->frame + nextRandom(random) % 1500);
    Command c;
    c.type = static_cast<Command::Type>(nextRandom(random) % 12);
    if (nextRandom(random) % 3) c.type = nextRandom(random) % 2 ? Command::PadOn : Command::PadOff;
    if (c.type == Command::Panic && nextRandom(random) % 10) c.type = Command::Tap;
    const bool loop = c.type == Command::Tap || c.type == Command::Select;
    c.index = static_cast<uint8_t>(nextRandom(random) % (loop ? kLoops : kPads));
    if (c.type == Command::PunchOn || c.type == Command::PunchOff) c.index %= 5;
    c.value = c.type == Command::RollOn ? static_cast<uint8_t>(nextRandom(random) % 3) : uint8_t{90};
    r->looper.command(c, static_cast<int>(nextRandom(random) % 400));
    if (nextRandom(random) % 20 == 0) {
      const LoopParam p = static_cast<LoopParam>(nextRandom(random) % kLoopParams);
      const int span = info(p).max - info(p).min + 1;
      r->params.set(static_cast<int>(nextRandom(random) % kLoops), p,
                    info(p).min + static_cast<int>(nextRandom(random) % static_cast<uint32_t>(span)));
    }
    if (nextRandom(random) % 40 == 0) {
      const SongParam p = static_cast<SongParam>(nextRandom(random) % kSongParams);
      const int span = info(p).max - info(p).min + 1;
      r->params.set(p, info(p).min + static_cast<int>(nextRandom(random) % static_cast<uint32_t>(span)));
    }
    CHECK(r->looper.hitCount() >= 0 && r->looper.hitCount() <= Looper::kMaxHits);
    if (i % 500 == 0) {
      // What it would save always opens again, and is the same song.
      std::vector<uint8_t> file(static_cast<size_t>(r->looper.encode(nullptr)));
      r->looper.encode(file.data());
      auto copy = rig();
      const bool opened = copy->looper.decode(file.data(), static_cast<int>(file.size()));
      CHECK(opened);
      std::vector<uint8_t> again(static_cast<size_t>(copy->looper.encode(nullptr)));
      copy->looper.encode(again.data());
      CHECK(file == again);
    }
  }
}

TEST(clack_a_song_comes_back_as_it_was) {
  auto r = rig();
  playFirstLoop(*r);
  r->tap(5 * kSecond - 9000, 2);
  r->hit(5 * kSecond, 'q');
  r->tap(6 * kSecond, 2);
  r->params.set(2, LoopParam::Ring, 70);
  r->params.set(SongParam::Sweep, -40);
  std::vector<uint8_t> file(static_cast<size_t>(r->looper.encode(nullptr)));
  CHECK_EQ(r->looper.encode(file.data()), file.size());
  auto copy = rig();
  playFirstLoop(*copy, 3000 + kSecond);  // something for it to replace
  CHECK(copy->looper.decode(file.data(), static_cast<int>(file.size())));
  CHECK_EQ(copy->looper.hitCount(), 5);
  CHECK_EQ(copy->looper.length(2), 2 * kTicksPerBeat);
  // The rings show its hits straight away.
  r->block();  // so the first one's are up to date too
  for (int l = 0; l < kLoops; ++l) CHECK(copy->looper.marks(l) == r->looper.marks(l));
  CHECK(copy->looper.marks(0) != 0 && copy->looper.marks(2) != 0);
  CHECK_EQ(copy->params.get(2, LoopParam::Ring), 70);
  CHECK_EQ(copy->params.get(SongParam::Sweep), -40);
  CHECK(!copy->looper.playing());
  copy->heard[0].clear();
  copy->send(copy->frame, Command::PlayStop);
  const int64_t start = copy->frame;
  copy->until(start + 2 * kSecond - 1000);
  checkHeard(*copy, 0, {start, start + 16000, start + 32000, start + 48000});
}

TEST(clack_a_damaged_song_changes_nothing) {
  auto r = rig();
  playFirstLoop(*r);
  std::vector<uint8_t> file(static_cast<size_t>(r->looper.encode(nullptr)));
  r->looper.encode(file.data());
  const int size = static_cast<int>(file.size());
  auto other = rig();
  other->params.set(SongParam::Sweep, 33);
  for (int n = 0; n < size; ++n) CHECK(!other->looper.decode(file.data(), n));
  std::vector<uint8_t> longer = file;
  longer.push_back(0);
  CHECK(!other->looper.decode(longer.data(), size + 1));
  CHECK_EQ(other->params.get(SongParam::Sweep), 33);
  // Any byte changed either still makes a song or is refused; it never breaks.
  uint32_t random = 3;
  for (int i = 0; i < 4000; ++i) {
    std::vector<uint8_t> bad = file;
    bad[nextRandom(random) % file.size()] = static_cast<uint8_t>(nextRandom(random));
    if (!other->looper.decode(bad.data(), size)) continue;
    for (int b = 0; b < 4; ++b) other->block();
  }
}
