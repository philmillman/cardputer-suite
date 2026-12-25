#include "clack/looper.h"

#include <cmath>

#include "seq/binary_io.h"

namespace clack {
namespace {

// Before there's a tempo, a tick is this many frames, so a first loop can last 46 seconds.
constexpr int kFreeTickFrames = 24;
// A first loop's tempo comes out between these, by taking it as 1, 2, 4 and so on beats.
constexpr float kSlowest = 80.0f;
constexpr float kFastest = 160.0f;
// Closing sooner than this is a finger bouncing.
constexpr int kShortestFrames = kSampleRate / 5;
constexpr int kShortestFree = 240;  // ticks
// A hit this soon before the beat was meant for it.
constexpr int kLead = kTicksPerBeat / 4;
constexpr int kClockTicks = kTicksPerBeat / 24;
constexpr uint8_t kFirstNote = 36;
constexpr int kDiceHits = 8;

constexpr uint8_t kMagic[4] = {'C', 'L', 'C', 'K'};
constexpr uint8_t kFormat = 1;

int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

int rollTicks(Roll roll, int feel) {
  const int straight = roll == Roll::Eighths ? 480 : (roll == Roll::Sixteenths ? 240 : 120);
  return feel ? straight * 2 / 3 : straight;
}

// The pitched pads: `a` is the sound as it is, and each key along is a step of the scale.
int scaleSemitones(Scale scale, int degree) {
  struct Steps {
    int count;
    int8_t at[12];
  };
  static constexpr Steps kSteps[] = {
      {5, {0, 3, 5, 7, 10}},          {5, {0, 2, 4, 7, 9}},
      {7, {0, 2, 3, 5, 7, 8, 10}},    {7, {0, 2, 4, 5, 7, 9, 11}},
      {12, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
  };
  const Steps& s = kSteps[static_cast<int>(scale)];
  int octave = degree / s.count;
  int step = degree % s.count;
  if (step < 0) {
    step += s.count;
    --octave;
  }
  return clampInt(octave * 12 + s.at[step], -36, 36);
}

}  // namespace

// ---- Time ----

bool Looper::anyLoops() const {
  for (const Loop& l : loops_) {
    if (l.state == LoopState::Playing || l.state == LoopState::Overdub) return true;
  }
  return false;
}

bool Looper::tempoFree() const {
  return static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) == TempoFrom::FirstLoop &&
         !anyLoops();
}

void Looper::setRate() {
  if (provisional_) {
    rate_ = ticks(1) / kFreeTickFrames;
    return;
  }
  if (static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) == TempoFrom::Midi &&
      clockFrames_ > 0.0f) {
    rate_ = static_cast<Time>(static_cast<float>(ticks(kClockTicks)) / clockFrames_) + bend_;
    return;
  }
  // Ticks a frame: BPM * 960 / 60 seconds / 32000.
  rate_ = ticks(static_cast<int64_t>(params_.get(SongParam::Tempo)) * kTicksPerBeat) /
          (int64_t{100} * 60 * kSampleRate);
}

void Looper::readParams() {
  const uint32_t version = params_.version();
  if (version == seen_ && rate_ != 0) return;
  seen_ = version;
  setRate();
  for (int l = 0; l < kLoops; ++l) engine_.setLoop(l, params_);
  tilting_ = true;  // the master's settings go in with the tilt, below

  const bool metronome = params_.get(SongParam::Metronome) != 0;
  if (metronome == metronome_) return;
  metronome_ = metronome;
  if (metronome && !playing_ && !provisional_) {
    // It needs a tempo to click at, so with nothing recorded that's now set by hand.
    if (tempoFree()) params_.set(SongParam::TempoFrom, static_cast<int>(TempoFrom::Set));
    play();
  } else if (!metronome && playing_ && !anyLoops()) {
    stop();
  }
}

Looper::Time Looper::span(int loop) const {
  const Time length = ticks(loops_[loop].length);
  return static_cast<Direction>(params_.get(loop, LoopParam::Direction)) == Direction::PingPong
             ? length * 2
             : length;
}

Looper::Time Looper::travelled(int loop, Time at) const {
  // In half speeds: 1, 2 or 4.
  return ((at - loops_[loop].origin) >> 1) << params_.get(loop, LoopParam::Speed);
}

Looper::Time Looper::timeOf(int loop, int position, bool back) const {
  const int length = loops_[loop].length;
  if (static_cast<Direction>(params_.get(loop, LoopParam::Direction)) == Direction::Backward) {
    return ticks(position ? length - position : 0);
  }
  return ticks(back && position ? 2 * length - position : position);
}

int Looper::positionAt(int loop, Time at) const {
  const int length = loops_[loop].length;
  const Direction direction = static_cast<Direction>(params_.get(loop, LoopParam::Direction));
  int p = roundTicks(floorMod(travelled(loop, at), span(loop)));
  if (direction == Direction::Backward) p = length - p;
  if (direction == Direction::PingPong && p > length) p = 2 * length - p;
  return p >= length ? 0 : (p < 0 ? 0 : p);
}

Looper::Time Looper::nextStep(Time at, int step) const {
  const Time size = ticks(step);
  const Time past = floorMod(at - baseOrigin_, size);
  return past == 0 ? at : at + size - past;
}

void Looper::snap(int loop, Hit& h, int step) const {
  const int p = (h.position + step / 2) / step * step;
  h.position = static_cast<uint16_t>(p >= loops_[loop].length ? 0 : p);
}

void Looper::markIfAhead(int loop, Hit& h, int within) const {
  const Time all = span(loop);
  const Time from = floorMod(travelled(loop, loops_[loop].playedTo), all);
  const bool pingPong =
      static_cast<Direction>(params_.get(loop, LoopParam::Direction)) == Direction::PingPong;
  for (int back = 0; back < (pingPong ? 2 : 1); ++back) {
    if (floorMod(timeOf(loop, h.position, back != 0) - from, all) < ticks(within)) h.flags |= kFresh;
  }
}

// ---- Loops ----

void Looper::play() {
  if (playing_ || tempoFree()) return;
  provisional_ = false;
  setRate();
  playing_ = true;
  // Everything from the top, together.
  baseOrigin_ = now_;
  for (Loop& l : loops_) l.origin = l.playedTo = now_;
  for (int i = 0; i < hitCount_; ++i) hits_[i].flags &= static_cast<uint8_t>(~kFresh);
  synced_ = false;
  if (params_.get(SongParam::ClockOut) &&
      static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) != TempoFrom::Midi) {
    midiOut_.push(midi::Event::realtime(midi::kStart));
  }
}

void Looper::stop() {
  for (int l = 0; l < kLoops; ++l) finishLoop(l, now_);
  if (!playing_) return;
  playing_ = false;
  engine_.fadeAll();
  for (Tail& t : tails_) {
    if (t.frames >= 0) sendNote(t.loop, t.struck.note, 0);
    t.frames = -1;
  }
  diceLeft_ = 0;
  if (params_.get(SongParam::ClockOut) &&
      static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) != TempoFrom::Midi) {
    midiOut_.push(midi::Event::realtime(midi::kStop));
  }
}

// Whatever a loop was in the middle of, done.
void Looper::finishLoop(int loop, Time at) {
  Loop& l = loops_[loop];
  if (l.state == LoopState::Armed) l.state = LoopState::Empty;
  if (l.state == LoopState::Recording) closeLoop(loop, at);
  if (l.state == LoopState::Recording) undo(loop);  // too short to be a loop
  if (l.state == LoopState::Overdub) l.state = LoopState::Playing;
}

void Looper::arm(int loop) { loops_[loop].state = LoopState::Armed; }

void Looper::tap(int loop, Time at) {
  if (loop < 0 || loop >= kLoops) return;
  const int before = selected_.load(std::memory_order_relaxed);
  if (before != loop) {
    finishLoop(before, at);
    selected_.store(loop, std::memory_order_relaxed);
  }
  Loop& l = loops_[loop];
  switch (l.state) {
    case LoopState::Empty: arm(loop); break;
    case LoopState::Armed: l.state = LoopState::Empty; break;
    case LoopState::Recording: closeLoop(loop, at); break;
    case LoopState::Overdub: l.state = LoopState::Playing; break;
    case LoopState::Playing:
      if (!playing_) {
        play();
      } else {
        l.state = LoopState::Overdub;
        l.pass = ++passes_;
        l.passUsed = false;
      }
      break;
  }
}

void Looper::startRecording(int loop, Time at) {
  purge(loop);
  Loop& l = loops_[loop];
  l.cleared = false;
  l.state = LoopState::Recording;
  if (tempoFree()) {
    provisional_ = true;
    playing_ = false;
    setRate();
  } else if (!playing_) {
    play();
  }
  l.began = at;
  l.length = 0;
  l.pass = ++passes_;
  l.passUsed = false;
}

int Looper::lockedLength(int raw) const {
  int first = 0;
  int count = 0;
  if (static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) == TempoFrom::FirstLoop) {
    first = base_ % 2 == 0 && base_ >= kTicksPerBeat ? base_ / 2 : base_;
    count = first == base_ ? 3 : 4;
  } else {
    first = params_.get(SongParam::BeatsPerBar) * kTicksPerBeat;
    count = 5;
    const int bars = params_.get(SongParam::Bars);
    if (bars > 0) {
      int length = first << (bars - 1);
      while (length > kMaxTicks) length /= 2;
      return length;
    }
  }
  int best = first;
  float bestOff = 1e9f;
  for (int i = 0, length = first; i < count && length <= kMaxTicks; ++i, length *= 2) {
    const float ratio = static_cast<float>(raw > 0 ? raw : 1) / static_cast<float>(length);
    const float off = ratio > 1.0f ? ratio : 1.0f / ratio;
    if (off < bestOff) {
      bestOff = off;
      best = length;
    }
  }
  return best;
}

Looper::Time Looper::lockedOrigin(Time began, int length) const {
  int unit = params_.get(SongParam::BeatsPerBar) * kTicksPerBeat;
  if (static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) == TempoFrom::FirstLoop) {
    unit = length < base_ ? length : base_;
  }
  const Time since = began + ticks(kLead) - baseOrigin_;
  return baseOrigin_ + since - floorMod(since, ticks(unit));
}

void Looper::closeFirst(int loop, Time at) {
  Loop& l = loops_[loop];
  const float frames = static_cast<float>(at - l.began) / static_cast<float>(rate_);
  const float seconds = frames / static_cast<float>(kSampleRate);
  int beats = 1;
  while (beats < 64 && 60.0f * static_cast<float>(beats) / seconds < kSlowest) beats *= 2;
  static_assert(kFastest == 2 * kSlowest, "one power of two always fits");
  const float bpm = 60.0f * static_cast<float>(beats) / seconds;
  l.length = beats * kTicksPerBeat;
  const float stretch = static_cast<float>(l.length) * static_cast<float>(ticks(1)) /
                        static_cast<float>(at - l.began);
  for (int i = 0; i < hitCount_; ++i) {
    Hit& h = hits_[i];
    if (!inLoop(h, loop)) continue;
    const int p = static_cast<int>(static_cast<float>(h.position) * stretch + 0.5f);
    h.position = static_cast<uint16_t>(p >= l.length ? l.length - 1 : p);
    if (h.held) {
      h.held = static_cast<uint16_t>(
          clampInt(static_cast<int>(static_cast<float>(h.held) * stretch + 0.5f), 1, l.length));
    }
  }
  const Time late = now_ - at;
  const Time freeRate = rate_;
  params_.set(SongParam::Tempo, static_cast<int>(bpm * 100.0f + 0.5f));
  provisional_ = false;
  l.state = LoopState::Playing;
  setRate();
  // It comes round again at `at`, which was this long ago in the new ticks.
  l.origin = now_ - late / (freeRate / kBlockFrames) * rate_ / kBlockFrames;
  l.playedTo = l.origin;
  base_ = l.length;
  baseOrigin_ = l.origin;
  playing_ = true;
  for (Live& k : live_) {
    if (k.down && k.rolling) k.nextRoll = nextStep(now_, rollTicks(k.roll, params_.get(SongParam::RollFeel)));
    if (k.down) k.at = now_ - (now_ - k.at) / (freeRate / kBlockFrames) * rate_ / kBlockFrames;
  }
  if (params_.get(SongParam::ClockOut)) midiOut_.push(midi::Event::realtime(midi::kStart));
}

void Looper::closeLoop(int loop, Time at) {
  Loop& l = loops_[loop];
  bool any = false;
  for (int i = 0; i < hitCount_ && !any; ++i) any = inLoop(hits_[i], loop);
  if (!any) {
    l.state = LoopState::Empty;
    provisional_ = false;
    setRate();
    return;
  }
  if (at < l.began) at = l.began;
  if (provisional_) {
    if ((at - l.began) / rate_ < kShortestFrames) return;
    closeFirst(loop, at);
  } else {
    const int raw = roundTicks(at - l.began);
    l.state = LoopState::Playing;
    if (static_cast<LengthMode>(params_.get(loop, LoopParam::Length)) == LengthMode::Free) {
      l.length = clampInt(raw, kShortestFree, kMaxTicks);
      l.origin = l.began;
    } else {
      l.length = lockedLength(raw);
      l.origin = lockedOrigin(l.began, l.length);
    }
    if (base_ == 0) base_ = l.length;
    const int shift = roundTicks(l.began - l.origin);
    for (int i = 0; i < hitCount_; ++i) {
      Hit& h = hits_[i];
      if (!inLoop(h, loop)) continue;
      int p = (h.position + shift) % l.length;
      if (p < 0) p += l.length;
      h.position = static_cast<uint16_t>(p);
      if (h.held > l.length) h.held = static_cast<uint16_t>(l.length);
    }
    l.playedTo = at;
  }
  if (params_.get(SongParam::Quantize)) {
    const int step = gridTicks(params_.get(SongParam::Grid));
    for (int i = 0; i < hitCount_; ++i) {
      Hit& h = hits_[i];
      if (!inLoop(h, loop)) continue;
      const int played = h.position;
      snap(loop, h, step);
      // One moved later, past the end of recording, was heard a moment ago.
      const int later = (h.position - played + l.length) % l.length;
      if (later == 0 || later >= step) continue;
      const Time ago = floorMod(travelled(loop, l.playedTo) - timeOf(loop, played, false), span(loop));
      if (ago < ticks(step)) markIfAhead(loop, h, step);
    }
  }
  l.marksDue = true;
  edits_.fetch_add(1, std::memory_order_relaxed);
}

void Looper::emptied(int loop) {
  Loop& l = loops_[loop];
  l.state = LoopState::Empty;
  l.marksDue = true;
  if (tempoFree() && !provisional_) {
    resume_ = playing_;
    base_ = 0;
    if (playing_) stop();
  }
}

void Looper::undo(int loop) {
  Loop& l = loops_[loop];
  edits_.fetch_add(1, std::memory_order_relaxed);
  if (l.state == LoopState::Armed) {
    l.state = LoopState::Empty;
    return;
  }
  if (l.state == LoopState::Empty) {
    if (!l.cleared) return;
    // Undo the clearing.
    for (int i = 0; i < hitCount_; ++i) {
      if (loopOf(hits_[i]) == loop) hits_[i].flags &= static_cast<uint8_t>(~kCleared);
    }
    l.cleared = false;
    l.state = LoopState::Playing;
    l.marksDue = true;
    if (base_ == 0) base_ = l.length;
    if (!playing_ && resume_) play();
    l.playedTo = now_;
    return;
  }
  int newest = -1;
  for (int i = 0; i < hitCount_; ++i) {
    if (inLoop(hits_[i], loop) && hits_[i].pass > newest) newest = hits_[i].pass;
  }
  bool left = false;
  for (int i = hitCount_ - 1; i >= 0; --i) {
    if (!inLoop(hits_[i], loop)) continue;
    if (l.state == LoopState::Recording || hits_[i].pass == newest) {
      removeHit(i);
    } else {
      left = true;
    }
  }
  l.marksDue = true;
  if (l.state == LoopState::Recording) {
    provisional_ = false;
    setRate();
  }
  if (!left) {
    emptied(loop);
  } else if (l.state == LoopState::Overdub) {
    l.pass = ++passes_;
    l.passUsed = false;
  }
}

void Looper::clearLoop(int loop) {
  Loop& l = loops_[loop];
  if (l.state == LoopState::Empty || l.state == LoopState::Armed || l.state == LoopState::Recording) {
    if (l.state != LoopState::Empty) undo(loop);
    return;
  }
  purge(loop);
  for (Live& k : live_) {
    if (k.down && k.loop == loop) k.hit = -1;
  }
  for (int i = 0; i < hitCount_; ++i) {
    if (loopOf(hits_[i]) == loop) hits_[i].flags |= kCleared;
  }
  l.cleared = true;
  emptied(loop);
  edits_.fetch_add(1, std::memory_order_relaxed);
}

// Forgets hits a loop was cleared of; every loop's when `loop` is -1.
void Looper::purge(int loop) {
  for (int i = hitCount_ - 1; i >= 0; --i) {
    if ((hits_[i].flags & kCleared) && (loop < 0 || loopOf(hits_[i]) == loop)) {
      loops_[loopOf(hits_[i])].cleared = false;
      removeHit(i);
    }
  }
}

void Looper::removeHit(int index) {
  const int last = --hitCount_;
  hits_[index] = hits_[last];
  for (Live& k : live_) {
    if (k.hit == index) {
      k.hit = -1;
    } else if (k.hit == last) {
      k.hit = index;
    }
  }
}

// ---- Keys ----

int Looper::record(const Live& live, Time at) {
  Loop& l = loops_[live.loop];
  if (l.state == LoopState::Armed) startRecording(live.loop, at);
  const bool recording = l.state == LoopState::Recording;
  if (!recording && !(l.state == LoopState::Overdub && playing_)) return -1;
  if (hitCount_ == kMaxHits) purge(-1);
  if (hitCount_ == kMaxHits) return -1;
  Hit h{};
  h.pad = live.pad;
  h.semitones = live.semitones;
  h.velocity = live.velocity;
  h.pass = l.pass;
  h.flags = live.loop;
  if (recording) {
    h.position = static_cast<uint16_t>(clampInt(roundTicks(at - l.began), 0, kMaxTicks - 1));
  } else {
    h.position = static_cast<uint16_t>(positionAt(live.loop, at));
    int within = 2;
    if (params_.get(SongParam::Quantize)) {
      within = gridTicks(params_.get(SongParam::Grid));
      snap(live.loop, h, within);
      // Two of the same on one step would only be louder.
      for (int i = 0; i < hitCount_; ++i) {
        Hit& o = hits_[i];
        if (inLoop(o, live.loop) && o.position == h.position && o.pad == h.pad &&
            o.semitones == h.semitones) {
          if (h.velocity > o.velocity) o.velocity = h.velocity;
          markIfAhead(live.loop, o, within);
          return -1;
        }
      }
    }
    markIfAhead(live.loop, h, within);
  }
  l.passUsed = true;
  l.marksDue = true;
  edits_.fetch_add(1, std::memory_order_relaxed);
  hits_[hitCount_] = h;
  return hitCount_++;
}

Looper::Struck Looper::strike(int loop, int pad, int semitones, uint8_t velocity, int offset) {
  const KitPad& k = kit(params_.get(loop, LoopParam::Kit)).pads[pad];
  Struck s;
  s.sound = k.sound;
  const int takes = bank_.takes(k.sound);
  if (takes > 0) {
    // Any take but the last one.
    int take = static_cast<int>(nextRandom(random_) % static_cast<uint32_t>(takes));
    if (take == lastTake_[k.sound]) take = (take + 1) % takes;
    lastTake_[k.sound] = static_cast<uint8_t>(take);
    s.take = static_cast<uint8_t>(take);
  }
  const float loose = static_cast<float>(params_.get(SongParam::Humanize)) * 0.01f;
  const float bend = loose * (randomUnit(random_) * 2.0f - 1.0f);
  s.speed = speedForSemitones(
      static_cast<float>(k.semitones + semitones + params_.get(loop, LoopParam::Pitch)) + bend);
  const float level = static_cast<float>(velocity) / 127.0f;
  s.gain = level * level * (1.0f - loose * 0.6f * randomUnit(random_));
  s.note = static_cast<uint8_t>(semitones ? clampInt(60 + semitones, 0, 127) : kFirstNote + padRank(pad));
  engine_.play(loop, bank_.press(s.sound, s.take), s.speed, s.gain, offset);
  sendNote(loop, s.note, velocity);
  shown_[loop].strikes.fetch_add(1, std::memory_order_relaxed);
  return s;
}

void Looper::letGo(int loop, const Struck& s, int offset) {
  sendNote(loop, s.note, 0);
  if (!params_.get(loop, LoopParam::Releases) || !kit(params_.get(loop, LoopParam::Kit)).releases) return;
  engine_.play(loop, bank_.release(s.sound, s.take), s.speed, s.gain, offset);
}

void Looper::addTail(int loop, const Struck& s, int frames) {
  for (Tail& t : tails_) {
    if (t.frames >= 0) continue;
    t.frames = frames < 0 ? 0 : frames;
    t.loop = static_cast<uint8_t>(loop);
    t.struck = s;
    return;
  }
  sendNote(loop, s.note, 0);
}

void Looper::padOn(int pad, uint8_t velocity, Time at, bool roll, Roll rate) {
  if (pad < 0 || pad >= kPads) return;
  if (live_[pad].down) padOff(pad, at);
  Live& k = live_[pad];
  k = Live{};
  k.down = true;
  k.loop = static_cast<uint8_t>(selected_.load(std::memory_order_relaxed));
  k.velocity = velocity;
  k.at = at;
  if (params_.get(SongParam::Pitched)) {
    k.pad = lastPad_[k.loop];
    k.semitones = static_cast<int8_t>(
        scaleSemitones(static_cast<Scale>(params_.get(SongParam::Scale)), padRank(pad) - 7));
  } else {
    k.pad = static_cast<uint8_t>(pad);
    lastPad_[k.loop] = k.pad;
  }
  if (roll) {
    k.rolling = true;
    k.roll = rate;
    k.nextRoll = playing_ ? nextStep(now_, rollTicks(rate, params_.get(SongParam::RollFeel))) : now_;
    return;
  }
  k.struck = strike(k.loop, k.pad, k.semitones, velocity, 0);
  k.hit = record(k, at);
}

void Looper::padOff(int pad, Time at) {
  if (pad < 0 || pad >= kPads || !live_[pad].down) return;
  Live& k = live_[pad];
  k.down = false;
  if (k.rolling) return;
  letGo(k.loop, k.struck, 0);
  if (k.hit < 0) return;
  // As long as it was held at the loop's own speed.
  const Loop& l = loops_[k.loop];
  Time held = at - k.at;
  if (l.state != LoopState::Recording) held = (held >> 1) << params_.get(k.loop, LoopParam::Speed);
  const int most = l.length ? l.length : kMaxTicks;
  hits_[k.hit].held = static_cast<uint16_t>(clampInt(roundTicks(held), 1, most));
  k.hit = -1;
}

void Looper::releaseAll() {
  for (int p = 0; p < kPads; ++p) padOff(p, now_);
}

void Looper::command(const Command& c, int late) {
  readParams();
  const Time at = heardAt(late);
  const int loop = selected_.load(std::memory_order_relaxed);
  switch (c.type) {
    case Command::PadOn:
      padOn(c.index, c.value, at, false, Roll::Eighths);
      break;
    case Command::PadOff:
      padOff(c.index, at);
      break;
    case Command::RollOn:
      padOn(c.index, kPlainVelocity, at, true, static_cast<Roll>(c.value > 2 ? 2 : c.value));
      break;
    case Command::Tap:
      tap(c.index, at);
      break;
    case Command::Select:
      if (c.index < kLoops && c.index != loop) {
        finishLoop(loop, at);
        selected_.store(c.index, std::memory_order_relaxed);
      }
      break;
    case Command::Undo:
      undo(loop);
      break;
    case Command::Clear:
      clearLoop(loop);
      break;
    case Command::PlayStop:
      if (playing_ || provisional_) {
        stop();
      } else {
        play();
      }
      break;
    case Command::TapTempo: {
      const int64_t frame = frame_ - late;
      const bool follow =
          static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) == TempoFrom::Midi;
      if (follow || provisional_) break;
      if (frame - lastTap_ > 2 * kSampleRate) {
        taps_ = 0;
        firstTap_ = frame;
      }
      lastTap_ = frame;
      if (++taps_ < 2) break;
      const float each = static_cast<float>(frame - firstTap_) / static_cast<float>(taps_ - 1);
      if (each < 1.0f) break;
      if (tempoFree()) params_.set(SongParam::TempoFrom, static_cast<int>(TempoFrom::Set));
      params_.set(SongParam::Tempo, static_cast<int>(6000.0f * static_cast<float>(kSampleRate) / each + 0.5f));
      break;
    }
    case Command::PunchOn:
      punch_ = static_cast<Punch>(c.index > 4 ? 0 : c.index);
      stutterLeft_ = 0;
      engine_.setPunch(punch_);
      break;
    case Command::PunchOff:
      if (static_cast<int>(punch_) != c.index) break;
      punch_ = Punch::None;
      engine_.setPunch(punch_);
      break;
    case Command::Panic:
      releaseAll();
      stop();
      punch_ = Punch::None;
      engine_.setPunch(punch_);
      engine_.clear();
      break;
  }
}

// ---- MIDI and motion ----

void Looper::sendNote(int loop, int note, int velocity) {
  if (!params_.get(SongParam::NotesOut)) return;
  const uint8_t channel = static_cast<uint8_t>(loop);
  midiOut_.push(velocity ? midi::Event::noteOn(channel, static_cast<uint8_t>(note), static_cast<uint8_t>(velocity))
                         : midi::Event::noteOff(channel, static_cast<uint8_t>(note)));
}

void Looper::midi(const midi::Event& e, int late) {
  readParams();
  Time at = heardAt(late);
  if (e.isNoteOn() || e.isNoteOff()) {
    const int channel = params_.get(SongParam::NotesInChannel);
    if (!params_.get(SongParam::NotesIn) || (channel && channel != e.channel() + 1)) return;
    const int rank = e.d1 - kFirstNote;
    if (rank < 0 || rank >= kPads) return;
    if (e.isNoteOn()) {
      padOn(padAtRank(rank), e.d2, at, false, Roll::Eighths);
    } else {
      padOff(padAtRank(rank), at);
    }
    return;
  }
  if (static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) != TempoFrom::Midi) return;
  if (e.status == midi::kStop) {
    startOnClock_ = false;
    stop();
  } else if (e.status == midi::kStart || e.status == midi::kContinue) {
    startOnClock_ = true;
  } else if (e.status == midi::kClock) {
    const int64_t frame = frame_ - late;
    const float gap = static_cast<float>(frame - lastClock_);
    const bool first = lastClock_ < 0 || gap > 8000.0f || gap < 1.0f;
    lastClock_ = frame;
    if (first) {
      clockFrames_ = 0.0f;
      clockSlip_ = 0.0f;
      clockOdd_ = false;
      synced_ = false;
    } else {
      // Each clock comes a little early or late of when it's due, which mustn't move the
      // tempo. Both the time and the tempo are corrected by a small part of the miss: the best
      // fit to every clock so far at first, so it settles fast, then a fixed part. One nowhere
      // near its time came late or followed a lost one; two running are a new tempo.
      const float miss = gap - clockFrames_ - clockSlip_;
      const bool odd = clockFrames_ > 0.0f && std::fabs(miss) > clockFrames_ * 0.25f;
      if (clockFrames_ == 0.0f || (odd && clockOdd_)) {
        clockFrames_ = gap;
        clockSlip_ = 0.0f;
        clocksSeen_ = 1;
        clockOdd_ = false;
      } else if (odd) {
        clockSlip_ = -miss;
        clockOdd_ = true;
      } else {
        constexpr int kSettled = 21;
        if (clocksSeen_ < kSettled) ++clocksSeen_;
        const float n = static_cast<float>(clocksSeen_);
        const float share = 1.0f / ((n + 1.0f) * (n + 2.0f));
        clockSlip_ = (2.0f * (2.0f * n + 1.0f) * share - 1.0f) * miss;
        clockFrames_ += 6.0f * share * miss;
        clockOdd_ = false;
      }
      const int tempo = static_cast<int>(6000.0f * static_cast<float>(kSampleRate) / (24.0f * clockFrames_) + 0.5f);
      const int shown = params_.get(SongParam::Tempo);
      if (tempo > shown + 20 || tempo < shown - 20) params_.set(SongParam::Tempo, tempo);
    }
    // The loops follow the smoothed clock.
    at += static_cast<Time>(clockSlip_ * static_cast<float>(rate_));
    if (startOnClock_) {
      startOnClock_ = false;
      if (playing_) stop();
      play();
      baseOrigin_ = at;
      for (Loop& l : loops_) l.origin = l.playedTo = at;
      clockAt_ = at;
      synced_ = true;
      bend_ = 0;
    } else if (playing_ && synced_) {
      clockAt_ += ticks(kClockTicks);
      const Time off = clockAt_ - at;
      if (off > ticks(kTicksPerBeat / 2) || off < -ticks(kTicksPerBeat / 2) || clockFrames_ <= 0.0f) {
        clockAt_ = at;
        bend_ = 0;
      } else {
        // Closes the gap over about eight clocks, too gently to hear.
        bend_ = off / static_cast<Time>(clockFrames_ * 8.0f);
      }
    } else if (playing_) {
      clockAt_ = at;
      synced_ = true;
      bend_ = 0;
    }
    setRate();
  }
}

void Looper::setMotion(float tilt, uint32_t shakes) {
  if (static_cast<TiltTo>(params_.get(SongParam::TiltTo)) != TiltTo::Off &&
      std::fabs(tilt - tilt_) > 0.004f) {
    tilt_ = tilt;
    tilting_ = true;
  }
  if (!shakesKnown_) {
    shakesKnown_ = true;
    shakes_ = shakes;
  }
  if (shakes != shakes_) {
    shakes_ = shakes;
    shake();
  }
}

void Looper::shake() {
  switch (static_cast<ShakeTo>(params_.get(SongParam::ShakeTo))) {
    case ShakeTo::Off:
      break;
    case ShakeTo::Stutter:
      if (punch_ != Punch::None) break;
      stutterLeft_ = kSampleRate / 2;
      punch_ = Punch::Stutter;
      engine_.setPunch(punch_);
      break;
    case ShakeTo::Dice:
      diceLeft_ = kDiceHits;
      diceAt_ = playing_ ? nextStep(now_, kTicksPerBeat / 4) : now_;
      break;
  }
}

// ---- A block ----

void Looper::playLoops(Time end) {
  struct Turn {
    Time from;
    Time span;
    Time width;
    Time before;   // how much of the width was already due when the block started
    Time block;
    // The same stretch in whole ticks and a little over, to pass by hits nowhere near it
    // without the long sums. Most of a full song's 2048 are, every block.
    int first;
    int window;
    int turn;  // the span
    bool on;
    bool audible;
    bool backward;
    bool pingPong;
  };
  Turn turns[kLoops];
  for (int l = 0; l < kLoops; ++l) {
    Loop& loop = loops_[l];
    Turn& t = turns[l];
    t.on = loop.state == LoopState::Playing || loop.state == LoopState::Overdub;
    if (!t.on) continue;
    const Time start = travelled(l, loop.playedTo);
    t.span = span(l);
    t.from = floorMod(start, t.span);
    t.width = travelled(l, end) - start;
    if (t.width > t.span) t.width = t.span;
    t.before = travelled(l, now_) - start;
    t.block = t.width - t.before;
    t.audible = params_.audible(l);
    const Direction direction = static_cast<Direction>(params_.get(l, LoopParam::Direction));
    t.backward = direction == Direction::Backward;
    t.pingPong = direction == Direction::PingPong;
    t.first = static_cast<int>(t.from >> 32);
    t.window = static_cast<int>(t.width >> 32) + 2;
    t.turn = static_cast<int>(t.span >> 32);
    loop.playedTo = end;
    if (t.from + t.width >= t.span && loop.state == LoopState::Overdub && loop.passUsed) {
      // Each time round is its own pass, so undo takes off one at a time.
      loop.pass = ++passes_;
      loop.passUsed = false;
    }
  }
  const int count = hitCount_;
  for (int i = 0; i < count; ++i) {
    Hit& h = hits_[i];
    const int l = loopOf(h);
    const Turn& t = turns[l];
    if (!t.on || (h.flags & kCleared)) continue;
    for (int back = 0; back < (t.pingPong && h.position ? 2 : 1); ++back) {
      // timeOf(), in ticks.
      int near = h.position;
      if (near && (t.backward || back)) near = t.turn - near;
      near -= t.first;
      if (near < 0) near += t.turn;
      if (near >= t.window) continue;
      Time due = timeOf(l, h.position, back != 0) - t.from;
      if (due < 0) due += t.span;
      if (due >= t.width) continue;
      if (h.flags & kFresh) {
        h.flags &= static_cast<uint8_t>(~kFresh);
        continue;
      }
      if (!t.audible) continue;
      const int chance = params_.get(l, LoopParam::Chance);
      if (chance < 100 && static_cast<int>(nextRandom(random_) % 100u) >= chance) continue;
      int offset = 0;
      if (due > t.before && t.block > 0) {
        offset = static_cast<int>((due - t.before) * kBlockFrames / t.block);
      }
      const Struck s = strike(l, h.pad, h.semitones, h.velocity, offset);
      // Still held down from being played: a short tap until it's let go.
      const Time held = ticks(h.held ? h.held : kClockTicks);
      const Time perFrame = (rate_ << params_.get(l, LoopParam::Speed)) >> 1;
      addTail(l, s, offset + static_cast<int>(held / (perFrame > 0 ? perFrame : 1)));
    }
  }
}

void Looper::playRolls(Time end) {
  for (Live& k : live_) {
    if (!k.down || !k.rolling) continue;
    while (k.nextRoll < end) {
      const Time at = k.nextRoll > now_ ? k.nextRoll : now_;
      const Time rate = rate_;
      const int offset = static_cast<int>((at - now_) / rate);
      const int step = rollTicks(k.roll, params_.get(SongParam::RollFeel));
      const Struck s = strike(k.loop, k.pad, k.semitones, k.velocity, offset);
      const int index = record(k, at);
      if (index >= 0) hits_[index].held = static_cast<uint16_t>(step / 2);
      addTail(k.loop, s, offset + static_cast<int>(ticks(step / 2) / rate_));
      k.nextRoll = at + ticks(step);
      // The first hit of the first loop has just changed what a tick is.
      if (rate_ != rate) return;
    }
  }
  if (diceLeft_ > 0) {
    while (diceLeft_ > 0 && diceAt_ < end) {
      const int offset = diceAt_ > now_ ? static_cast<int>((diceAt_ - now_) / rate_) : 0;
      const int loop = selected_.load(std::memory_order_relaxed);
      const int pad = static_cast<int>(nextRandom(random_) % kPads);
      const uint8_t velocity = static_cast<uint8_t>(60 + nextRandom(random_) % 60u);
      const Struck s = strike(loop, pad, 0, velocity, offset);
      addTail(loop, s, offset + static_cast<int>(ticks(kTicksPerBeat / 8) / rate_));
      diceAt_ += ticks(kTicksPerBeat / 4);
      --diceLeft_;
    }
  }
}

void Looper::playTails() {
  for (Tail& t : tails_) {
    if (t.frames < 0) continue;
    if (t.frames < kBlockFrames) {
      letGo(t.loop, t.struck, t.frames);
      t.frames = -1;
    } else {
      t.frames -= kBlockFrames;
    }
  }
}

void Looper::playClock(Time end) {
  if (!playing_) return;
  if (params_.get(SongParam::Metronome)) {
    const Time at = nextStep(now_, kTicksPerBeat);
    if (at < end) {
      const Time bar = ticks(kTicksPerBeat) * params_.get(SongParam::BeatsPerBar);
      engine_.click(floorMod(at - baseOrigin_, bar) == 0, static_cast<int>((at - now_) / rate_));
    }
  }
  if (params_.get(SongParam::ClockOut) &&
      static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) != TempoFrom::Midi) {
    for (Time at = nextStep(now_, kClockTicks); at < end; at += ticks(kClockTicks)) {
      midiOut_.push(midi::Event::realtime(midi::kClock));
    }
  }
}

void Looper::process() {
  readParams();
  // Recording that's gone on as long as it can, or as long as it was asked to.
  for (int l = 0; l < kLoops; ++l) {
    Loop& loop = loops_[l];
    if (loop.state != LoopState::Recording) continue;
    Time close = loop.began + ticks(kMaxTicks - 1);
    const bool byHand =
        static_cast<TempoFrom>(params_.get(SongParam::TempoFrom)) != TempoFrom::FirstLoop;
    const bool locked =
        static_cast<LengthMode>(params_.get(l, LoopParam::Length)) == LengthMode::Locked;
    if (!provisional_ && byHand && locked && params_.get(SongParam::Bars) > 0) {
      const int length = lockedLength(0);
      close = lockedOrigin(loop.began, length) + ticks(length);
    }
    if (now_ >= close) closeLoop(l, close);
  }

  if (stutterLeft_ > 0 && (stutterLeft_ -= kBlockFrames) <= 0) {
    punch_ = Punch::None;
    engine_.setPunch(punch_);
  }
  if (tilting_) {
    tilting_ = false;
    const float perBeat = static_cast<float>(ticks(kTicksPerBeat)) / static_cast<float>(rate_);
    const bool tilts = static_cast<TiltTo>(params_.get(SongParam::TiltTo)) != TiltTo::Off;
    engine_.setMaster(params_, provisional_ ? static_cast<float>(kSampleRate) / 2.0f : perBeat,
                      tilts ? tilt_ * static_cast<float>(params_.get(SongParam::TiltDepth)) * 0.01f : 0.0f);
  }

  playTails();
  if (playing_) playLoops(now_ + rate_ * kBlockFrames);
  playClock(now_ + rate_ * kBlockFrames);
  playRolls(now_ + rate_ * kBlockFrames);
  now_ += rate_ * kBlockFrames;
  frame_ += kBlockFrames;
  publish();
}

// ---- For the screens ----

void Looper::updateMarks(int loop) {
  Loop& l = loops_[loop];
  l.marksDue = false;
  uint64_t marks = 0;
  if (l.length > 0 && l.state != LoopState::Empty && l.state != LoopState::Recording) {
    for (int i = 0; i < hitCount_; ++i) {
      if (inLoop(hits_[i], loop)) marks |= uint64_t{1} << (hits_[i].position * kMarks / l.length);
    }
  }
  shown_[loop].marksLow.store(static_cast<uint32_t>(marks), std::memory_order_relaxed);
  shown_[loop].marksHigh.store(static_cast<uint32_t>(marks >> 32), std::memory_order_relaxed);
}

void Looper::publish() {
  for (int i = 0; i < kLoops; ++i) {
    Loop& l = loops_[i];
    Shown& s = shown_[i];
    if (l.marksDue) updateMarks(i);
    s.state.store(static_cast<uint8_t>(l.state), std::memory_order_relaxed);
    if (l.state == LoopState::Recording) {
      s.length.store(static_cast<uint32_t>(clampInt(roundTicks(now_ - l.began), 0, kMaxTicks)),
                     std::memory_order_relaxed);
      s.phase.store(0, std::memory_order_relaxed);
    } else {
      s.length.store(l.state == LoopState::Empty ? 0u : static_cast<uint32_t>(l.length),
                     std::memory_order_relaxed);
      const bool turning = playing_ && l.length > 0;
      s.phase.store(turning ? static_cast<uint16_t>(static_cast<uint32_t>(positionAt(i, now_)) * 65535u /
                                                    static_cast<uint32_t>(l.length))
                            : uint16_t{0},
                    std::memory_order_relaxed);
    }
  }
  shownPlaying_.store(playing_ || provisional_, std::memory_order_relaxed);
  shownTempo_.store(!tempoFree(), std::memory_order_relaxed);
  const int beats = params_.get(SongParam::BeatsPerBar);
  shownBeat_.store(playing_ ? static_cast<int>(floorMod(now_ - baseOrigin_, ticks(kTicksPerBeat) * beats) /
                                               ticks(kTicksPerBeat))
                            : 0,
                   std::memory_order_relaxed);
  shownHits_.store(hitCount_, std::memory_order_relaxed);
  shownPunch_.store(static_cast<uint8_t>(punch_), std::memory_order_relaxed);
}

// ---- The song ----

void Looper::halt() {
  releaseAll();
  stop();
  publish();
}

void Looper::newSong() {
  playing_ = provisional_ = metronome_ = resume_ = false;
  hitCount_ = 0;
  base_ = 0;
  passes_ = 0;
  for (Loop& l : loops_) l = Loop{};
  for (Live& k : live_) k = Live{};
  for (Tail& t : tails_) t.frames = -1;
  for (uint8_t& p : lastPad_) p = 10;
  selected_.store(0, std::memory_order_relaxed);
  diceLeft_ = stutterLeft_ = 0;
  punch_ = Punch::None;
  engine_.setPunch(punch_);
  engine_.clear();
  params_.reset();
  setRate();
  publish();
}

int Looper::encode(uint8_t* out) const {
  seq::Writer w{out};
  for (uint8_t b : kMagic) w.u8(b);
  w.u8(kFormat);
  w.u8(kLoops);
  w.u8(kLoopParams);
  w.u8(kSongParams);
  for (int p = 0; p < kSongParams; ++p) {
    w.u16(static_cast<uint16_t>(params_.get(static_cast<SongParam>(p))));
  }
  w.u16(static_cast<uint16_t>(base_));
  for (int l = 0; l < kLoops; ++l) {
    for (int p = 0; p < kLoopParams; ++p) {
      w.u16(static_cast<uint16_t>(params_.get(l, static_cast<LoopParam>(p))));
    }
    const bool used =
        loops_[l].state == LoopState::Playing || loops_[l].state == LoopState::Overdub;
    uint16_t count = 0;
    for (int i = 0; used && i < hitCount_; ++i) count += inLoop(hits_[i], l) ? 1 : 0;
    w.u16(count);
    if (count == 0) continue;
    w.u16(static_cast<uint16_t>(loops_[l].length));
    for (int i = 0; i < hitCount_; ++i) {
      const Hit& h = hits_[i];
      if (!inLoop(h, l)) continue;
      w.u16(h.position);
      w.u16(h.held);
      w.u16(h.pass);
      w.u8(h.pad);
      w.u8(static_cast<uint8_t>(h.semitones));
      w.u8(h.velocity);
    }
  }
  return w.n;
}

bool Looper::decode(const uint8_t* data, int size) {
  // Read twice: once to check it all, then again to take it.
  for (int turn = 0; turn < 2; ++turn) {
    const bool take = turn == 1;
    seq::Reader r{data, size};
    for (uint8_t b : kMagic) r.ok &= r.u8() == b;
    r.ok &= r.u8() == kFormat;
    r.ok &= r.u8() == kLoops;
    const int loopParams = r.u8();
    const int songParams = r.u8();
    if (!r.ok) return false;
    if (take) newSong();
    // A file from an older version has fewer settings, and the rest stay as they start.
    for (int p = 0; p < songParams; ++p) {
      const int v = static_cast<int16_t>(r.u16());
      if (take && p < kSongParams) params_.set(static_cast<SongParam>(p), v);
    }
    const int base = r.u16();
    if (base > kMaxTicks) return false;
    if (take) base_ = base;
    int total = 0;
    for (int l = 0; l < kLoops; ++l) {
      for (int p = 0; p < loopParams; ++p) {
        const int v = static_cast<int16_t>(r.u16());
        if (take && p < kLoopParams) params_.set(l, static_cast<LoopParam>(p), v);
      }
      const int count = r.u16();
      if (!r.ok || (total += count) > kMaxHits) return false;
      if (count == 0) continue;
      const int length = r.u16();
      if (length < kShortestFree || length > kMaxTicks || base == 0) return false;
      if (take) {
        loops_[l].length = length;
        loops_[l].state = LoopState::Playing;
        loops_[l].marksDue = true;  // newSong() has shown it empty
      }
      for (int i = 0; i < count; ++i) {
        Hit h{};
        h.position = r.u16();
        h.held = r.u16();
        h.pass = r.u16();
        h.pad = r.below(kPads);
        h.semitones = static_cast<int8_t>(r.u8());
        h.velocity = r.below(128);
        h.flags = static_cast<uint8_t>(l);
        if (!r.ok || h.position >= length || h.held > length || h.semitones < -36 ||
            h.semitones > 36 || h.velocity == 0) {
          return false;
        }
        if (take) {
          hits_[hitCount_++] = h;
          if (h.pass > passes_) passes_ = h.pass;
        }
      }
    }
    if (!r.ok || r.n != size) return false;
  }
  // The metronome doesn't start by itself when a song opens.
  metronome_ = params_.get(SongParam::Metronome) != 0;
  setRate();
  publish();
  return true;
}

}  // namespace clack
