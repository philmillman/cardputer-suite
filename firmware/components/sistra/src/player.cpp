#include "sistra/player.h"

#include <algorithm>
#include <cmath>

namespace sistra {
namespace {

constexpr uint8_t kPadNote = 60;
// Each MIDI clock is 24 per beat; the sequencer's ticks are 96.
constexpr int kTicksPerClock = kPpqn / 24;

}  // namespace

void Player::setSample(int slot, const SampleRef& ref) {
  if (slot >= 0 && slot < kProjectSamples) samples_[slot] = ref;
}

void Player::clearSamples() {
  for (SampleRef& s : samples_) s = SampleRef{};
}

uint32_t Player::nextRandom() {
  random_ ^= random_ << 13;
  random_ ^= random_ >> 17;
  random_ ^= random_ << 5;
  return random_;
}

float Player::framesPerTick() const {
  const uint32_t bpm = bpm_.load(std::memory_order_relaxed);
  return static_cast<float>(kSampleRate) * 60.0f * 100.0f /
         (static_cast<float>(bpm ? bpm : 12000) * static_cast<float>(kPpqn));
}

void Player::start() {
  playing_.store(true, std::memory_order_relaxed);
  // Free LFOs start with the pattern, so a 1-bar LFO lines up with the bar.
  engine_.restartLfos();
  patternTick_ = 0;
  for (int t = 0; t < kTracks; ++t) {
    localTick_[t] = 0;
    trackTick_[t].store(0, std::memory_order_relaxed);
    trackStep_[t].store(0, std::memory_order_relaxed);
  }
  chainRepeat_ = 0;
  if (project_.chainLength > 0) {
    chainIndex_.store(0, std::memory_order_relaxed);
    pattern_.store(project_.chain[0].pattern, std::memory_order_relaxed);
  } else {
    chainIndex_.store(-1, std::memory_order_relaxed);
  }
  const int q = queued_.exchange(-1);
  if (q >= 0) pattern_.store(q, std::memory_order_relaxed);
  // The first tick is right at the start of this block.
  tickAt_ = frame_ << 16;
  extTicksLeft_ = 0;
}

void Player::stop() {
  playing_.store(false, std::memory_order_relaxed);
  // Notes that were placed but haven't started are dropped; their note-offs still go,
  // so nothing hangs.
  int kept = 0;
  for (int i = 0; i < queued_count_; ++i) {
    if (!queue_[i].on) queue_[kept++] = queue_[i];
  }
  queued_count_ = kept;
  for (int t = 0; t < kTracks; ++t) engine_.noteOff(t, Engine::kAnyNote, 0);
}


void Player::command(const PlayerCommand& c) {
  switch (c.type) {
    case PlayerCommand::Play:
      start();
      break;
    case PlayerCommand::Stop:
      stop();
      break;
    case PlayerCommand::QueuePattern:
      if (c.value >= kPatterns) break;
      if (playing()) {
        queued_.store(c.value, std::memory_order_relaxed);
      } else {
        pattern_.store(c.value, std::memory_order_relaxed);
        queued_.store(-1, std::memory_order_relaxed);
      }
      break;
    case PlayerCommand::PadOn:
      if (c.track < kTracks) pad(c.track, c.velocity, 0, kPadNote);
      break;
    case PlayerCommand::PadOff:
      if (c.track < kTracks) engine_.noteOff(c.track, kPadNote, 0);
      break;
    case PlayerCommand::Preview: {
      engine_.fadeTrack(Engine::kPreview);
      VoiceParams p;
      p.sample = c.sample;
      p.gain = 0.9f;
      engine_.noteOn(Engine::kPreview, p, kPadNote, 0, 0, 1);
      break;
    }
    case PlayerCommand::StopPreview:
      engine_.fadeTrack(Engine::kPreview);
      break;
    case PlayerCommand::Panic:
      stop();
      queued_count_ = 0;
      engine_.fadeAll();
      break;
  }
}

void Player::pad(int track, uint8_t velocity, int extraSemitones, uint8_t note) {
  const VoiceParams p = voiceFor(project_, track, nullptr, samples_, velocity, extraSemitones);
  const Sound& s = project_.tracks[track].sound;
  engine_.noteOn(track, p, note, 0, s.choke, s.poly);
  hits_[track].fetch_add(1, std::memory_order_relaxed);
}

void Player::midi(const midi::Event& e) {
  if (e.isRealtime()) {
    if (!project_.externalClock) return;
    switch (e.status) {
      case midi::kClock: {
        if (clocked_ && frame_ > lastClockFrame_) {
          const float gap = static_cast<float>(frame_ - lastClockFrame_);
          // A gap of over a second is a pause, not a tempo.
          if (gap < static_cast<float>(kSampleRate)) {
            clockFrames_ = clockFrames_ > 0.0f ? clockFrames_ + (gap - clockFrames_) * 0.2f : gap;
            const float bpm = static_cast<float>(kSampleRate) * 60.0f * 100.0f /
                              (clockFrames_ * 24.0f);
            bpm_.store(static_cast<uint32_t>(bpm), std::memory_order_relaxed);
          }
        }
        lastClockFrame_ = frame_;
        clocked_ = true;
        if (!playing()) return;
        tick(0);
        extTicksLeft_ = kTicksPerClock - 1;
        extTickAt_ = clockFrames_ > 0.0f ? clockFrames_ / kTicksPerClock : 0.0f;
        break;
      }
      case midi::kStart:
        start();
        break;
      case midi::kContinue:
        playing_.store(true, std::memory_order_relaxed);
        break;
      case midi::kStop:
        stop();
        break;
      default:
        break;
    }
    return;
  }
  const uint8_t channel = e.channel();
  if (e.isNoteOn()) {
    if (channel == project_.midiChannel) {
      for (int t = 0; t < kTracks; ++t) {
        if (project_.trackNote(t) == e.d1) pad(t, e.d2, 0, e.d1);
      }
    } else if (channel < kTracks) {
      // A track's own channel plays it chromatically, from middle C.
      pad(channel, e.d2, static_cast<int>(e.d1) - 60, e.d1);
    }
  } else if (e.isNoteOff()) {
    if (channel == project_.midiChannel) {
      for (int t = 0; t < kTracks; ++t) {
        if (project_.trackNote(t) == e.d1) engine_.noteOff(t, e.d1, 0);
      }
    } else if (channel < kTracks) {
      engine_.noteOff(channel, e.d1, 0);
    }
  }
}

void Player::setMotion(float tiltX, float tiltY, uint32_t shakes) {
  engine_.setMotion(tiltX, tiltY);
  // The first count seen is where the board was at start-up, not a shake.
  if (shakesKnown_ && shakes != shakesSeen_) {
    engine_.shake();
    shakePending_ = true;  // played with the project, in process()
  }
  shakesKnown_ = true;
  shakesSeen_ = shakes;
}

void Player::stutter() {
  const int track = project_.mix.shakeTrack - 1;
  if (track < 0 || track >= kTracks) return;
  const Sound& s = project_.tracks[track].sound;
  Event on;
  on.track = static_cast<uint8_t>(track);
  on.params = voiceFor(project_, track, nullptr, samples_, 110);
  if (!on.params.sample.loaded()) return;
  on.choke = s.choke;
  on.poly = s.poly;
  const float spacing = framesPerTick() * static_cast<float>(kPpqn / 4);
  const int repeats = std::clamp<int>(project_.mix.shakeRepeats, 1, kMaxShakeRepeats);
  for (int k = 0; k < repeats; ++k) {
    on.at = frame_ + static_cast<uint64_t>(spacing * static_cast<float>(k));
    on.note = kPadNote;
    if (!schedule(on)) return;
    Event off;
    off.track = on.track;
    off.on = false;
    off.note = kPadNote;
    off.at = on.at + static_cast<uint64_t>(spacing * 0.9f);
    schedule(off);
  }
}

bool Player::schedule(const Event& e) {
  if (queued_count_ >= kQueue) return false;
  queue_[queued_count_++] = e;
  return true;
}

void Player::fire(int track, int stepIndex, const Step& step, float delayFrames, int offset) {
  if (step.probability < 100 && nextRandom() % 100 >= step.probability) return;
  const int pattern = pattern_.load(std::memory_order_relaxed);
  int16_t locks[static_cast<int>(Param::kCount)];
  project_.locks.forStep(pattern, track, stepIndex, locks);
  Event on;
  on.track = static_cast<uint8_t>(track);
  on.on = true;
  on.params = voiceFor(project_, track, locks, samples_, step.velocity);
  if (!on.params.sample.loaded()) return;
  const float stepFrames = framesPerTick() * static_cast<float>(project_.tracks[track].stepTicks);
  const int hitsInStep = step.ratchet < 1 ? 1 : step.ratchet;
  const float spacing = stepFrames / static_cast<float>(hitsInStep);
  const float gate = spacing * static_cast<float>(step.gate) / kGateUnit;
  const uint64_t base = frame_ + static_cast<uint64_t>(offset);
  const Sound& sound = project_.tracks[track].sound;
  on.choke = sound.choke;
  on.poly = sound.poly;
  for (int k = 0; k < hitsInStep; ++k) {
    const float at = delayFrames + spacing * static_cast<float>(k);
    on.at = base + static_cast<uint64_t>(at > 0.0f ? at : 0.0f);
    // Sequenced notes take numbers 1..127 in turn, apart from the pads' 60.
    do {
      nextNote_ = nextNote_ >= 127 ? 1 : static_cast<uint8_t>(nextNote_ + 1);
    } while (nextNote_ == kPadNote);
    on.note = nextNote_;
    if (!schedule(on)) return;
    Event off;
    off.track = static_cast<uint8_t>(track);
    off.on = false;
    off.note = on.note;
    // Ratchets cut each other off; a gate of more than a step holds the last one.
    const float len = (k + 1 < hitsInStep && gate > spacing) ? spacing * 0.95f : gate;
    off.at = on.at + static_cast<uint64_t>(len > 1.0f ? len : 1.0f);
    schedule(off);
  }
}

void Player::tick(int offset) {
  const int pattern = pattern_.load(std::memory_order_relaxed);
  const float perTick = framesPerTick();
  bool anySolo = false;
  for (const Track& t : project_.tracks) anySolo = anySolo || t.solo;
  for (int t = 0; t < kTracks; ++t) {
    const Track& track = project_.tracks[t];
    const uint32_t st = track.stepTicks ? track.stepTicks : kDefaultStepTicks;
    const uint32_t len = project_.lengths[pattern][t];
    const uint32_t loop = st * len;
    const uint32_t tt = localTick_[t] % loop;
    const uint32_t phase = tt % st;
    const int stepIndex = static_cast<int>(tt / st);
    const bool audible = !track.muted && (!anySolo || track.solo);
    auto swingTicks = [&](int index) {
      // The off-beat of each pair moves later, up to a full triplet feel at 75%.
      if ((index & 1) == 0 || project_.swing <= 50) return 0.0f;
      return (static_cast<float>(project_.swing) * 0.02f - 1.0f) * static_cast<float>(st);
    };
    if (audible) {
      if (phase == 0) {
        const Step* s = project_.steps.find(pattern, t, stepIndex);
        if (s && s->nudge >= 0) {
          fire(t, stepIndex, *s, (swingTicks(stepIndex) + static_cast<float>(s->nudge)) * perTick,
               offset);
        }
      }
      // A step nudged early plays during the step before it.
      const int next = (stepIndex + 1) % static_cast<int>(len);
      const Step* n = project_.steps.find(pattern, t, next);
      if (n && n->nudge < 0 && static_cast<int>(phase) == static_cast<int>(st) + n->nudge) {
        fire(t, next, *n, swingTicks(next) * perTick, offset);
      }
    }
    if (phase == 0) {
      trackStep_[t].store(stepIndex, std::memory_order_relaxed);
    }
    trackTick_[t].store(tt, std::memory_order_relaxed);
    localTick_[t] = (tt + 1) % loop;
  }
  if (++patternTick_ >= project_.patternTicks(pattern)) endOfPattern();
}

void Player::endOfPattern() {
  patternTick_ = 0;
  for (uint32_t& t : localTick_) t = 0;
  const int q = queued_.exchange(-1);
  if (q >= 0) {
    pattern_.store(q, std::memory_order_relaxed);
    // A pattern picked by hand takes the chain off.
    chainIndex_.store(-1, std::memory_order_relaxed);
    return;
  }
  int index = chainIndex_.load(std::memory_order_relaxed);
  if (index < 0 || project_.chainLength == 0) return;
  if (index >= project_.chainLength) index = 0;
  if (++chainRepeat_ < project_.chain[index].repeats) return;
  chainRepeat_ = 0;
  index = (index + 1) % project_.chainLength;
  chainIndex_.store(index, std::memory_order_relaxed);
  pattern_.store(project_.chain[index].pattern, std::memory_order_relaxed);
}

void Player::applyMix() {
  bool anySolo = false;
  for (const Track& t : project_.tracks) anySolo = anySolo || t.solo;
  for (int t = 0; t < kTracks; ++t) {
    const Track& track = project_.tracks[t];
    const bool audible = !track.muted && (!anySolo || track.solo);
    engine_.setTrackGain(t, audible ? 1.0f : 0.0f);
  }
  // Each track's shared LFO, at the tempo the player follows.
  const float bpm = static_cast<float>(bpm_.load(std::memory_order_relaxed)) / 100.0f;
  for (int t = 0; t < kTracks; ++t) {
    const Sound& s = project_.tracks[t].sound;
    const bool used = s.lfoTarget != ModTarget::Off && s.lfoTrigger != LfoTrigger::Hit;
    engine_.setTrackLfo(t, s.lfoShape, s.lfoTrigger, used ? lfoRateHz(s.lfoRate, bpm) : 0.0f);
  }
  const Mix& m = project_.mix;
  FxParams fx;
  fx.delayFrames = framesPerTick() * static_cast<float>(delaySyncTicks(m.delaySync));
  fx.delayFeedback = static_cast<float>(m.delayFeedback) / 127.0f * 0.95f;
  fx.delayTone = static_cast<float>(m.delayTone) / 127.0f;
  fx.delayReturn = static_cast<float>(m.delayReturn) / 127.0f;
  fx.reverbSize = static_cast<float>(m.reverbSize) / 127.0f;
  fx.reverbDecay = static_cast<float>(m.reverbDecay) / 127.0f;
  fx.reverbDamp = static_cast<float>(m.reverbDamp) / 127.0f;
  fx.reverbReturn = static_cast<float>(m.reverbReturn) / 127.0f;
  const float master = static_cast<float>(m.master) / 127.0f;
  fx.master = master * master;
  fx.drive = static_cast<float>(m.drive) / 127.0f;
  fx.grit = static_cast<float>(m.grit) / 127.0f;
  engine_.setFx(fx);
}

void Player::dispatch() {
  const uint64_t end = frame_ + kBlockFrames;
  int kept = 0;
  // Note-offs before note-ons at the same frame, so a retrigger isn't released.
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < queued_count_; ++i) {
      Event& e = queue_[i];
      if (e.at >= end || e.on != (pass == 1)) continue;
      const int offset = e.at > frame_ ? static_cast<int>(e.at - frame_) : 0;
      if (e.on) {
        engine_.noteOn(e.track, e.params, e.note, offset, e.choke, e.poly);
        hits_[e.track].fetch_add(1, std::memory_order_relaxed);
      } else {
        engine_.noteOff(e.track, e.note, offset);
      }
      e.at = UINT64_MAX;  // done
    }
  }
  for (int i = 0; i < queued_count_; ++i) {
    if (queue_[i].at != UINT64_MAX) queue_[kept++] = queue_[i];
  }
  queued_count_ = kept;
}

void Player::process() {
  if (!project_.externalClock) bpm_.store(project_.bpmHundredths, std::memory_order_relaxed);
  applyMix();
  if (shakePending_) {
    shakePending_ = false;
    stutter();
  }
  const uint64_t end = frame_ + kBlockFrames;
  if (playing()) {
    if (!project_.externalClock) {
      const uint64_t step = static_cast<uint64_t>(framesPerTick() * 65536.0f);
      while (tickAt_ < (end << 16)) {
        const uint64_t at = tickAt_ >> 16;
        tick(at > frame_ ? static_cast<int>(at - frame_) : 0);
        tickAt_ += step;
      }
    } else {
      while (extTicksLeft_ > 0 && extTickAt_ < static_cast<float>(kBlockFrames)) {
        tick(extTickAt_ > 0.0f ? static_cast<int>(extTickAt_) : 0);
        --extTicksLeft_;
        extTickAt_ += clockFrames_ / kTicksPerClock;
      }
      extTickAt_ -= static_cast<float>(kBlockFrames);
    }
  }
  dispatch();
  frame_ = end;
}

void Player::skip() {
  dispatch();
  frame_ += kBlockFrames;
  if (project_.externalClock) extTickAt_ -= static_cast<float>(kBlockFrames);
}

}  // namespace sistra

namespace sistra {

void Player::hold() {
  frame_ += kBlockFrames;
  tickAt_ += static_cast<uint64_t>(kBlockFrames) << 16;
  for (int i = 0; i < queued_count_; ++i) queue_[i].at += kBlockFrames;
}

}  // namespace sistra
