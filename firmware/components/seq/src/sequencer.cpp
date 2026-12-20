#include "seq/sequencer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace seq {

using midi::Event;

namespace {

// Bit n set means pitch class n above the root is in the scale.
constexpr uint16_t kScaleMasks[static_cast<int>(Scale::kCount)] = {
    0xFFF,  // Chromatic
    0xAB5,  // Major
    0x5AD,  // Minor
    0x6AD,  // Dorian
    0x5AB,  // Phrygian
    0xAD5,  // Lydian
    0x6B5,  // Mixolydian
    0x9AD,  // Harmonic minor
    0x295,  // Major pentatonic
    0x4A9,  // Minor pentatonic
};

struct ChordShape {
  uint8_t count;
  int8_t intervals[Sequencer::kMaxOutputPerNote - 1];
};

constexpr ChordShape kChordShapes[static_cast<int>(ChordGen::kCount)] = {
    {0, {0, 0, 0}},     // Off
    {1, {12, 0, 0}},    // Octave
    {1, {7, 0, 0}},     // Fifth
    {2, {7, 12, 0}},    // Power
    {2, {4, 7, 0}},     // Major
    {2, {3, 7, 0}},     // Minor
    {2, {2, 7, 0}},     // Sus2
    {2, {5, 7, 0}},     // Sus4
    {3, {4, 7, 11}},    // Major 7
    {3, {3, 7, 10}},    // Minor 7
};

constexpr uint64_t kAccumulatorPerTick = 6000000000ull;  // 60e6 us, x100 for bpm hundredths
constexpr uint32_t kLiveEchoLengthTicks = 12;
constexpr uint32_t kModIntervalTicks = 2;
constexpr uint32_t kNoCycle = 0xFFFFFFFFu;

inline bool isDue(uint32_t tick, uint32_t now) {
  return static_cast<int32_t>(now - tick) >= 0;
}

uint8_t snapToScale(int note, Scale scale, uint8_t root) {
  const uint16_t mask = kScaleMasks[static_cast<int>(scale)];
  for (int distance = 0; distance < 12; ++distance) {
    // Ties go downward.
    for (int sign : {-1, 1}) {
      const int candidate = note + sign * distance;
      if (candidate < 0 || candidate > 127) continue;
      const int pitchClass = ((candidate - root) % 12 + 12) % 12;
      if ((mask >> pitchClass) & 1) return static_cast<uint8_t>(candidate);
    }
  }
  return static_cast<uint8_t>(note);
}

}  // namespace

Sequencer::Sequencer(Project& project, midi::Sink& out) : project_(project), out_(out) {
  std::memset(sounding_, 0, sizeof(sounding_));
  std::memset(arps_, 0, sizeof(arps_));
  std::memset(live_, 0, sizeof(live_));
  for (auto& trackMods : mods_) {
    for (ModState& mod : trackMods) mod = {-1, 0, 0, kNoCycle, 0, EnvStage::Idle, 0, 0.0f, 0.0f};
  }
}

uint32_t Sequencer::nextRandom() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

// Transport

void Sequencer::start() {
  if (playing_) stop();
  playing_ = true;
  patternTick_ = 0;
  transportTick_ = 0;
  clockDivider_ = 0;
  modDivider_ = 0;
  tickAccumulator_ = 0;
  for (int t = 0; t < kTracks; ++t) {
    for (int m = 0; m < kCcMods; ++m) {
      if (project_.tracks[t].mods[m].source != ModSource::Lfo) continue;
      ModState& state = mods_[t][m];
      state.lastValue = -1;
      state.lfoOrigin = 0;
      state.lastCycle = kNoCycle;
      state.randomB = static_cast<uint8_t>(nextRandom() & 0x7F);
    }
  }
  std::memset(trackTick_, 0, sizeof(trackTick_));
  chainIndex_ = 0;
  chainRepeat_ = 0;
  if (chainMode_ && project_.chainLength > 0) pattern_ = project_.chain[0].pattern;
  if (clockSource_ == ClockSource::Internal) {
    out_.send(Event::realtime(midi::kStart));
    tick();  // step 0 and the first clock go out straight away
  }
}

void Sequencer::resetMods() {
  for (auto& track : mods_) {
    for (ModState& state : track) {
      state.lastValue = -1;
      state.stage = EnvStage::Idle;
      state.level = 0.0f;
      state.lfoOrigin = 0;
      state.lastCycle = kNoCycle;
      state.randomB = static_cast<uint8_t>(nextRandom() & 0x7F);
    }
  }
}

void Sequencer::stop() {
  if (!playing_) {
    allSoundingOff();
    return;
  }
  playing_ = false;
  queuedPattern_ = -1;
  if (clockSource_ == ClockSource::Internal) out_.send(Event::realtime(midi::kStop));
  allSoundingOff();
}

void Sequencer::resume() {
  if (playing_) return;
  playing_ = true;
  if (clockSource_ == ClockSource::Internal) out_.send(Event::realtime(midi::kContinue));
}

void Sequencer::setClockSource(ClockSource source) {
  if (source == clockSource_) return;
  stop();
  clockSource_ = source;
}

void Sequencer::advanceMicros(uint32_t micros) {
  if (clockSource_ != ClockSource::Internal) return;
  tickAccumulator_ += static_cast<uint64_t>(micros) * project_.bpmHundredths * kPpqn;
  while (tickAccumulator_ >= kAccumulatorPerTick) {
    tickAccumulator_ -= kAccumulatorPerTick;
    tick();
  }
}

void Sequencer::handleMidi(const Event& e) {
  if (e.isRealtime()) {
    if (clockSource_ != ClockSource::External) return;
    switch (e.status) {
      case midi::kClock:
        for (int i = 0; i < kTicksPerMidiClock; ++i) tick();
        break;
      case midi::kStart:
        start();
        break;
      case midi::kContinue:
        resume();
        break;
      case midi::kStop:
        stop();
        break;
      default:
        break;
    }
    return;
  }
  if (e.isNoteOn()) {
    liveNoteOn(e.d1, e.d2);
  } else if (e.isNoteOff()) {
    liveNoteOff(e.d1);
  }
}

uint32_t Sequencer::tapTempo(uint64_t nowMicros) {
  project_.bpmHundredths = tap_.tap(nowMicros, project_.bpmHundredths);
  return project_.bpmHundredths;
}

// Pattern handling

void Sequencer::queuePattern(uint8_t pattern) {
  if (pattern >= kPatterns) return;
  if (playing_) {
    queuedPattern_ = pattern;
  } else {
    switchPattern(pattern);
  }
}

void Sequencer::switchPattern(uint8_t pattern) {
  pattern_ = pattern;
  std::memset(trackTick_, 0, sizeof(trackTick_));
}

void Sequencer::checkPatternBoundary() {
  const uint32_t length = std::max<uint16_t>(project_.patternTicks[pattern_], 1);
  if (patternTick_ < length) return;
  patternTick_ = 0;
  if (queuedPattern_ >= 0) {
    switchPattern(static_cast<uint8_t>(queuedPattern_));
    queuedPattern_ = -1;
    return;
  }
  if (!chainMode_ || project_.chainLength == 0) return;
  const ChainEntry& entry = project_.chain[chainIndex_];
  if (++chainRepeat_ < std::max<uint8_t>(entry.repeats, 1)) return;
  chainRepeat_ = 0;
  chainIndex_ = static_cast<uint8_t>((chainIndex_ + 1) % project_.chainLength);
  switchPattern(project_.chain[chainIndex_].pattern);
}

int Sequencer::stepPosition(uint8_t track) const {
  const Track& t = project_.tracks[track];
  const uint32_t stepTicks = std::max<uint8_t>(t.stepTicks, 1);
  const uint32_t length = std::max<uint8_t>(project_.lengths[pattern_][track], 1);
  return static_cast<int>((trackTick_[track] / stepTicks) % length);
}

// The tick

void Sequencer::tick() {
  runDueEvents();  // note-offs land before anything new this tick
  if (playing_) {
    if (clockSource_ == ClockSource::Internal) {
      if (clockDivider_ == 0) out_.send(Event::realtime(midi::kClock));
      clockDivider_ = (clockDivider_ + 1) % kTicksPerMidiClock;
    }
    checkPatternBoundary();
    if (patternTick_ == 0) triggerPatternEnvelopes();
    firePatternSteps();
  }
  runArps();
  runMods();
  runDueEvents();
  ++now_;
  if (playing_) {
    ++patternTick_;
    ++transportTick_;
    for (uint32_t& t : trackTick_) ++t;
  }
}

void Sequencer::runDueEvents() {
  if (scheduledCount_ == 0) return;
  // Offs first, so a repeated note ends before its next attack.
  for (const bool wantOff : {true, false}) {
    // Envelopes move first, so a synth hears the new CC value before the attack.
    if (!wantOff) {
      for (int i = 0; i < scheduledCount_; ++i) {
        const Scheduled& s = scheduled_[i];
        if (isDue(s.tick, now_) && !s.event.isNoteOff()) noteStarted(s.track);
      }
    }
    int write = 0;
    for (int i = 0; i < scheduledCount_; ++i) {
      const Scheduled& s = scheduled_[i];
      if (isDue(s.tick, now_) && s.event.isNoteOff() == wantOff) {
        if (wantOff) {
          sendNoteOff(s.event.channel(), s.event.d1);
          noteEnded(s.track);
        } else {
          sendNoteOn(s.event.channel(), s.event.d1, s.event.d2);
        }
      } else {
        scheduled_[write++] = s;
      }
    }
    scheduledCount_ = write;
  }
}

void Sequencer::firePatternSteps() {
  for (uint8_t t = 0; t < kTracks; ++t) {
    const Track& track = project_.tracks[t];
    const uint32_t stepTicks = std::max<uint8_t>(track.stepTicks, 1);
    if (trackTick_[t] % stepTicks != 0) continue;
    const uint32_t length = std::max<uint8_t>(project_.lengths[pattern_][t], 1);
    if (project_.silenced(t)) continue;
    const auto stepIndex = static_cast<uint8_t>((trackTick_[t] / stepTicks) % length);
    // Swing: the second step of each pair plays late, by up to half a step at 75%.
    const uint32_t swing = std::clamp(project_.swing, kMinSwing, kMaxSwing) - kMinSwing;
    fireStep(t, stepIndex, (stepIndex & 1) ? stepTicks * swing / 50 : 0);
  }
}

void Sequencer::fireStep(uint8_t t, uint8_t stepIndex, uint32_t delay) {
  const Step* step = project_.steps.find(pattern_, t, stepIndex);
  if (!step || step->count == 0) return;
  if (step->probability < 100 && (nextRandom() % 100) >= step->probability) return;

  const Track& track = project_.tracks[t];
  const uint32_t stepTicks = std::max<uint8_t>(track.stepTicks, 1);

  if (track.arp.mode != ArpMode::Off) {
    ArpState& arp = arps_[t];
    if (arp.live) return;  // live playing takes over the arp
    arp.count = std::min<uint8_t>(step->count, kArpHeld);
    std::memcpy(arp.held, step->notes, arp.count);
    arp.velocity = step->velocity;
    arp.untilTick = now_ + delay + std::max<uint32_t>(stepTicks * step->gate / 100, 1);
    arp.nextTick = now_ + delay;
    arp.position = 0;
    return;
  }

  const uint32_t ratchet = std::max<uint8_t>(step->ratchet, 1);
  const uint32_t slot = stepTicks / ratchet;
  const uint32_t length = std::max<uint32_t>(slot * step->gate / 100, 1);
  for (uint32_t r = 0; r < ratchet; ++r) {
    for (int n = 0; n < step->count; ++n) {
      emitNote(t, step->notes[n], step->velocity, now_ + delay + r * slot, length);
    }
  }
}

// Arpeggiator

int Sequencer::arpLength(const ArpState& arp, const ArpConfig& config) const {
  return arp.count * std::clamp<uint8_t>(config.octaves, 1, 4);
}

uint8_t Sequencer::arpNote(ArpState& arp, const ArpConfig& config) {
  uint8_t sorted[kArpHeld];
  std::memcpy(sorted, arp.held, arp.count);
  if (config.mode != ArpMode::AsPlayed) std::sort(sorted, sorted + arp.count);

  const int length = arpLength(arp, config);
  const int period = config.mode == ArpMode::UpDown && length > 1 ? 2 * length - 2 : length;
  const int position = arp.position % period;
  int index = position;
  switch (config.mode) {
    case ArpMode::Down:
      index = length - 1 - position;
      break;
    case ArpMode::UpDown:
      index = position < length ? position : 2 * length - 2 - position;
      break;
    case ArpMode::Random:
      index = static_cast<int>(nextRandom() % static_cast<uint32_t>(length));
      break;
    default:
      break;
  }
  arp.position = (position + 1) % period;
  const int note = sorted[index % arp.count] + 12 * (index / arp.count);
  return static_cast<uint8_t>(note > 127 ? sorted[index % arp.count] : note);
}

void Sequencer::runArps() {
  for (uint8_t t = 0; t < kTracks; ++t) {
    ArpState& arp = arps_[t];
    if (arp.count == 0) continue;
    const Track& track = project_.tracks[t];
    const bool expired = !arp.live && isDue(arp.untilTick, now_);
    if (track.arp.mode == ArpMode::Off || expired) {
      arp.count = 0;
      arp.live = false;
      continue;
    }
    if (!isDue(arp.nextTick, now_)) continue;
    const uint32_t rate = std::max<uint8_t>(track.arp.rateTicks, 1);
    arp.nextTick = now_ + rate;
    if (project_.silenced(t)) continue;
    const uint8_t note = arpNote(arp, track.arp);
    emitNote(t, note, arp.velocity, now_, std::max<uint32_t>(rate * track.arp.gate / 100, 1));
  }
}

// CC modulation

void Sequencer::noteStarted(uint8_t t) {
  const bool wasSilent = trackNotes_[t] == 0;
  ++trackNotes_[t];
  const Track& track = project_.tracks[t];
  if (project_.silenced(t)) return;
  const bool anySolo = anyModSolo();
  // Restarting twice on one tick changes nothing, so a chord counts once.
  for (uint8_t m = 0; m < kCcMods; ++m) {
    const CcMod& mod = track.mods[m];
    if (anySolo && !mod.solo) continue;
    if (mod.source == ModSource::Lfo && mod.lfo.retrigger && playing_) {
      ModState& state = mods_[t][m];
      state.lfoOrigin = transportTick_;
      state.lastCycle = kNoCycle;
      sendModValue(t, m, lfoLevel(mod.lfo, state));
    } else if (mod.source == ModSource::Envelope &&
               (mod.env.trigger == EnvTrigger::Note ||
                (mod.env.trigger == EnvTrigger::Legato && wasSilent))) {
      triggerEnvelope(t, m);
    }
  }
}

void Sequencer::noteEnded(uint8_t t) {
  // runMods() starts the release, which leaves a same-tick off and on as a retrigger.
  if (trackNotes_[t] > 0) --trackNotes_[t];
}

void Sequencer::triggerPatternEnvelopes() {
  const bool anySolo = anyModSolo();
  for (uint8_t t = 0; t < kTracks; ++t) {
    const Track& track = project_.tracks[t];
    if (project_.silenced(t)) continue;
    for (uint8_t m = 0; m < kCcMods; ++m) {
      const CcMod& mod = track.mods[m];
      if (anySolo && !mod.solo) continue;
      if (mod.source == ModSource::Envelope && mod.env.trigger == EnvTrigger::Pattern) {
        triggerEnvelope(t, m);
      }
    }
  }
}

void Sequencer::triggerShakeEnvelopes() {
  const bool anySolo = anyModSolo();
  for (uint8_t t = 0; t < kTracks; ++t) {
    const Track& track = project_.tracks[t];
    if (project_.silenced(t)) continue;
    for (uint8_t m = 0; m < kCcMods; ++m) {
      const CcMod& mod = track.mods[m];
      if (anySolo && !mod.solo) continue;
      if (mod.source == ModSource::Envelope && mod.env.trigger == EnvTrigger::Shake) {
        triggerEnvelope(t, m);
      }
    }
  }
}

bool Sequencer::anyModSolo() const {
  for (const Track& track : project_.tracks) {
    for (const CcMod& mod : track.mods) {
      if (mod.solo) return true;
    }
  }
  return false;
}

float Sequencer::motionLevel(const MotionConfig& motion) const {
  switch (motion.axis) {
    case MotionAxis::TiltX: return std::clamp(0.5f + 0.5f * tiltX_, 0.0f, 1.0f);
    case MotionAxis::TiltY: return std::clamp(0.5f + 0.5f * tiltY_, 0.0f, 1.0f);
    case MotionAxis::Shake: return std::clamp(shake_, 0.0f, 1.0f);
  }
  return 0.0f;
}

void Sequencer::triggerEnvelope(uint8_t t, uint8_t m) {
  const EnvConfig& env = project_.tracks[t].mods[m].env;
  ModState& state = mods_[t][m];
  advanceEnvelope(env, state);
  // Attacks start from the current level, so a retrigger never makes the CC jump.
  state.startLevel = state.level;
  state.stage = EnvStage::Attack;
  state.stageStart = now_;
  advanceEnvelope(env, state);
  sendModValue(t, m, state.level);
}

void Sequencer::parkEnvelope(uint8_t t, uint8_t m) {
  ModState& state = mods_[t][m];
  if (state.stage == EnvStage::Idle) return;
  state.stage = EnvStage::Idle;
  state.level = 0.0f;
  if (project_.tracks[t].mods[m].source == ModSource::Envelope) sendModValue(t, m, 0.0f);
}

void Sequencer::advanceEnvelope(const EnvConfig& env, ModState& state) const {
  const float sustain = static_cast<float>(std::min<uint8_t>(env.sustain, 100)) / 100.0f;
  for (;;) {
    const uint32_t elapsed = now_ - state.stageStart;
    switch (state.stage) {
      case EnvStage::Idle:
        state.level = 0.0f;
        return;
      case EnvStage::Attack:
        if (elapsed < env.attackTicks) {
          const float progress =
              static_cast<float>(elapsed) / static_cast<float>(env.attackTicks);
          state.level = state.startLevel + (1.0f - state.startLevel) * progress;
          return;
        }
        state.stageStart += env.attackTicks;
        state.stage = EnvStage::Decay;
        break;
      case EnvStage::Decay:
        if (elapsed < env.decayTicks) {
          const float progress = static_cast<float>(elapsed) / static_cast<float>(env.decayTicks);
          state.level = 1.0f + (sustain - 1.0f) * progress;
          return;
        }
        state.stageStart += env.decayTicks;
        state.level = sustain;
        if (env.oneShot || env.trigger == EnvTrigger::Pattern || env.trigger == EnvTrigger::Shake) {
          state.startLevel = sustain;
          state.stage = EnvStage::Release;
        } else {
          state.stage = EnvStage::Sustain;
        }
        break;
      case EnvStage::Sustain:
        state.level = sustain;
        return;
      case EnvStage::Release:
        if (elapsed < env.releaseTicks) {
          const float progress =
              static_cast<float>(elapsed) / static_cast<float>(env.releaseTicks);
          state.level = state.startLevel * (1.0f - progress);
          return;
        }
        state.stage = EnvStage::Idle;
        state.level = 0.0f;
        return;
    }
  }
}

float Sequencer::lfoLevel(const LfoConfig& lfo, ModState& state) {
  const uint32_t period = std::max<uint16_t>(lfo.periodTicks, 1);
  const uint32_t ticks =
      transportTick_ - state.lfoOrigin + period * std::min<uint8_t>(lfo.phase, 99) / 100;
  const uint32_t cycle = ticks / period;
  const float phase = static_cast<float>(ticks % period) / static_cast<float>(period);
  if (cycle != state.lastCycle) {
    state.lastCycle = cycle;
    state.randomA = state.randomB;
    state.randomB = static_cast<uint8_t>(nextRandom() & 0x7F);
  }
  switch (lfo.shape) {
    case LfoShape::Sine:
      return 0.5f + 0.5f * std::sin(2.0f * 3.14159265f * phase);
    case LfoShape::Triangle:
      return phase < 0.5f ? phase * 2.0f : 2.0f - phase * 2.0f;
    case LfoShape::Ramp:
      return phase;
    case LfoShape::Saw:
      return 1.0f - phase;
    case LfoShape::Square:
      return phase < 0.5f ? 1.0f : 0.0f;
    case LfoShape::SampleHold:
      return static_cast<float>(state.randomB) / 127.0f;
    case LfoShape::SmoothRandom:
      return (static_cast<float>(state.randomA) * (1.0f - phase) +
              static_cast<float>(state.randomB) * phase) /
             127.0f;
  }
  return 0.0f;
}

bool Sequencer::sendModValue(uint8_t t, uint8_t m, float level) {
  const Track& track = project_.tracks[t];
  const CcMod& mod = track.mods[m];
  ModState& state = mods_[t][m];
  const int value = mod.valueAt(level);
  if (value == state.lastValue) return false;
  state.lastValue = static_cast<int16_t>(value);
  const uint8_t channel = mod.channel < 0 ? track.channel : static_cast<uint8_t>(mod.channel);
  out_.send(Event::cc(channel, mod.cc, static_cast<uint8_t>(value)));
  return true;
}

void Sequencer::runMods() {
  // A shake fires its envelopes straight away, whether or not the transport is running.
  // The first count seen is where the board was, not a shake.
  if (!shakesKnown_ || shakes_ != shakesSeen_) {
    if (shakesKnown_) triggerShakeEnvelopes();
    shakesKnown_ = true;
    shakesSeen_ = shakes_;
  }
  const bool due = modDivider_ == 0;
  modDivider_ = (modDivider_ + 1) % kModIntervalTicks;
  if (!due) return;
  constexpr int kModCount = kTracks * kCcMods;
  // DIN writes block the sequencer task and USB drops packets when its FIFO is full, so
  // CC movement can't be allowed to crowd out notes and clock.
  int budget = ccPerUpdate_;
  const int first = nextMod_;
  const bool anySolo = anyModSolo();
  bool silenced[kTracks];
  for (int t = 0; t < kTracks; ++t) silenced[t] = project_.silenced(t);
  for (int i = 0; i < kModCount && budget > 0; ++i) {
    const int index = (first + i) % kModCount;
    const uint8_t t = static_cast<uint8_t>(index / kCcMods);
    const uint8_t m = static_cast<uint8_t>(index % kCcMods);
    const Track& track = project_.tracks[t];
    const CcMod& mod = track.mods[m];
    ModState& state = mods_[t][m];
    if (mod.source == ModSource::Off) {
      state.stage = EnvStage::Idle;
      state.lastValue = -1;
      continue;
    }
    if (silenced[t] || (anySolo && !mod.solo)) {
      parkEnvelope(t, m);
      continue;
    }
    float level = 0.0f;
    if (mod.source == ModSource::Lfo) {
      if (!playing_) continue;
      level = lfoLevel(mod.lfo, state);
    } else if (mod.source == ModSource::Motion) {
      // Playing or not, like a hand on a knob. Only a change goes out.
      level = motionLevel(mod.motion);
    } else {
      // An idle envelope stays quiet, so powering on doesn't move anything.
      if (state.stage == EnvStage::Idle) continue;
      advanceEnvelope(mod.env, state);
      const bool heldByNotes = state.stage == EnvStage::Attack || state.stage == EnvStage::Decay ||
                               state.stage == EnvStage::Sustain;
      const bool oneShot = mod.env.oneShot || mod.env.trigger == EnvTrigger::Pattern ||
                           mod.env.trigger == EnvTrigger::Shake;
      if (heldByNotes && !oneShot && trackNotes_[t] == 0) {
        state.startLevel = state.level;
        state.stage = EnvStage::Release;
        state.stageStart = now_;
      }
      level = state.level;
    }
    // Whoever missed out goes first next time, so nothing starves under load.
    if (sendModValue(t, m, level) && --budget == 0) nextMod_ = (index + 1) % kModCount;
  }
}

// MIDI effects and output

int Sequencer::transformNote(const FxConfig& fx, uint8_t note, uint8_t* out) const {
  const ChordShape& shape = kChordShapes[static_cast<int>(fx.chord)];
  const int root = note + fx.transpose;
  int count = 0;
  for (int i = -1; i < shape.count; ++i) {
    const int candidate = i < 0 ? root : root + shape.intervals[i];
    if (candidate < 0 || candidate > 127) continue;
    const uint8_t snapped = snapToScale(candidate, fx.scale, fx.scaleRoot);
    bool duplicate = false;
    for (int j = 0; j < count; ++j) duplicate = duplicate || out[j] == snapped;
    if (!duplicate) out[count++] = snapped;
  }
  return count;
}

uint8_t Sequencer::transformVelocity(const FxConfig& fx, uint8_t velocity) {
  int v = velocity;
  switch (fx.curve) {
    case VelocityCurve::Thru:
      break;
    case VelocityCurve::Fixed:
      v = fx.curveAmount;
      break;
    case VelocityCurve::Scale:
      v = v * fx.curveAmount / 100;
      break;
    case VelocityCurve::Compress:
      v = (v + fx.curveAmount) / 2;
      break;
  }
  if (fx.humanizeVelocity > 0) {
    const int span = 2 * fx.humanizeVelocity + 1;
    v += static_cast<int>(nextRandom() % static_cast<uint32_t>(span)) - fx.humanizeVelocity;
  }
  return static_cast<uint8_t>(std::clamp(v, 1, 127));
}

void Sequencer::emitNote(uint8_t t, uint8_t note, uint8_t velocity, uint32_t atTick,
                         uint32_t lengthTicks) {
  const Track& track = project_.tracks[t];
  const FxConfig& fx = track.fx;
  uint8_t outputs[kMaxOutputPerNote];
  const int count = transformNote(fx, note, outputs);
  for (int i = 0; i < count; ++i) {
    const uint8_t v = transformVelocity(fx, velocity);
    const uint32_t delay =
        fx.humanizeTicks > 0 ? nextRandom() % (static_cast<uint32_t>(fx.humanizeTicks) + 1) : 0;
    const uint32_t at = atTick + delay;
    schedulePair(t, outputs[i], v, at, lengthTicks);
    int echoVelocity = v;
    for (uint32_t e = 1; e <= fx.echoRepeats; ++e) {
      echoVelocity = echoVelocity * fx.echoDecay / 100;
      if (echoVelocity < 1) break;
      schedulePair(t, outputs[i], static_cast<uint8_t>(echoVelocity), at + e * fx.echoTicks,
                   lengthTicks);
    }
  }
}

bool Sequencer::schedulePair(uint8_t t, uint8_t note, uint8_t velocity, uint32_t atTick,
                             uint32_t lengthTicks) {
  // Always both or neither: a lone note-on would stick.
  if (scheduledCount_ + 2 > kSchedulerSize) {
    ++dropped_;
    return false;
  }
  const uint8_t channel = project_.tracks[t].channel;
  scheduled_[scheduledCount_++] = {atTick, Event::noteOn(channel, note, velocity), t};
  scheduled_[scheduledCount_++] = {atTick + std::max<uint32_t>(lengthTicks, 1),
                                   Event::noteOff(channel, note), t};
  return true;
}

void Sequencer::sendNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) {
  uint8_t& count = sounding_[channel][note];
  // Re-attack a note that's still ringing, and only send the final off once
  // the last overlapping copy has ended.
  if (count > 0) out_.send(Event::noteOff(channel, note));
  if (count < 255) ++count;
  out_.send(Event::noteOn(channel, note, velocity));
}

void Sequencer::sendNoteOff(uint8_t channel, uint8_t note) {
  uint8_t& count = sounding_[channel][note];
  if (count == 0) return;
  if (--count == 0) out_.send(Event::noteOff(channel, note));
}

void Sequencer::allSoundingOff() {
  scheduledCount_ = 0;
  std::memset(trackNotes_, 0, sizeof(trackNotes_));
  for (ArpState& arp : arps_) {
    arp.count = 0;
    arp.live = false;
  }
  for (LiveNote& l : live_) l.used = false;
  for (uint8_t ch = 0; ch < 16; ++ch) {
    for (uint8_t note = 0; note < 128; ++note) {
      if (sounding_[ch][note] == 0) continue;
      sounding_[ch][note] = 0;
      out_.send(Event::noteOff(ch, note));
    }
  }
  for (uint8_t t = 0; t < kTracks; ++t) {
    for (uint8_t m = 0; m < kCcMods; ++m) parkEnvelope(t, m);
  }
}

// Live input

void Sequencer::liveNoteOn(uint8_t note, uint8_t velocity) {
  liveNoteOff(note);  // a repeat of a held note restarts it
  LiveNote* slot = nullptr;
  for (LiveNote& l : live_) {
    if (!l.used) {
      slot = &l;
      break;
    }
  }
  if (!slot) {
    ++dropped_;
    return;
  }

  const Track& track = project_.tracks[liveTrack_];
  slot->used = true;
  slot->input = note;
  slot->channel = track.channel;
  slot->track = liveTrack_;
  slot->count = 0;
  slot->arpTrack = -1;

  if (track.arp.mode != ArpMode::Off) {
    ArpState& arp = arps_[liveTrack_];
    if (!arp.live) {
      arp.count = 0;
      arp.live = true;
      arp.position = 0;
      arp.nextTick = now_;
    }
    if (arp.count < kArpHeld) arp.held[arp.count++] = note;
    arp.velocity = velocity;
    slot->arpTrack = static_cast<int8_t>(liveTrack_);
    return;
  }

  const FxConfig& fx = track.fx;
  slot->count = static_cast<uint8_t>(transformNote(fx, note, slot->outputs));
  for (int i = 0; i < slot->count; ++i) {
    const uint8_t v = transformVelocity(fx, velocity);
    noteStarted(liveTrack_);
    sendNoteOn(track.channel, slot->outputs[i], v);
    int echoVelocity = v;
    for (uint32_t e = 1; e <= fx.echoRepeats; ++e) {
      echoVelocity = echoVelocity * fx.echoDecay / 100;
      if (echoVelocity < 1) break;
      schedulePair(liveTrack_, slot->outputs[i], static_cast<uint8_t>(echoVelocity),
                   now_ + e * fx.echoTicks, kLiveEchoLengthTicks);
    }
  }
}

void Sequencer::liveNoteOff(uint8_t note) {
  for (LiveNote& l : live_) {
    if (!l.used || l.input != note) continue;
    l.used = false;
    if (l.arpTrack >= 0) {
      ArpState& arp = arps_[l.arpTrack];
      for (int i = 0; i < arp.count; ++i) {
        if (arp.held[i] != note) continue;
        for (int j = i; j + 1 < arp.count; ++j) arp.held[j] = arp.held[j + 1];
        --arp.count;
        break;
      }
      if (arp.count == 0) arp.live = false;
    } else {
      // Uses the notes recorded at note-on, so changing transpose or the live
      // track while holding a key can't leave a note stuck.
      for (int i = 0; i < l.count; ++i) {
        sendNoteOff(l.channel, l.outputs[i]);
        noteEnded(l.track);
      }
    }
    return;
  }
}

}  // namespace seq
