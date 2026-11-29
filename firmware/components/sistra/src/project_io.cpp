#include "sistra/project_io.h"

#include <cstring>
#include <initializer_list>

#include "seq/binary_io.h"

namespace sistra {
namespace {

using seq::Reader;
using seq::Writer;

constexpr uint8_t kMagic[4] = {'S', 'I', 'S', 'T'};
// Version 2 added each sound's modulation, the shake's track, the mix's drive and grit, and
// two lockable settings.
constexpr uint8_t kFormat = 2;

}  // namespace

const uint8_t kStepTicks[kStepTickChoices] = {6, 8, 12, 16, 24, 32, 48, 64, 96};

const char* stepTicksName(uint8_t ticks) {
  switch (ticks) {
    case 6: return "1/64";
    case 8: return "1/32T";
    case 12: return "1/32";
    case 16: return "1/16T";
    case 24: return "1/16";
    case 32: return "1/8T";
    case 48: return "1/8";
    case 64: return "1/4T";
    case 96: return "1/4";
    default: return "?";
  }
}

namespace {

bool validStepTicks(uint8_t ticks) {
  for (uint8_t t : kStepTicks) {
    if (t == ticks) return true;
  }
  return false;
}

void writeSound(const Sound& s, Writer& w) {
  w.u8(s.sample);
  w.u8(static_cast<uint8_t>(s.pitch));
  w.u8(static_cast<uint8_t>(s.fine));
  w.u16(s.start);
  w.u16(s.end);
  w.u16(s.loop);
  w.u8(static_cast<uint8_t>(s.loopMode));
  w.u8(s.reverse ? 1 : 0);
  w.u8(s.oneShot ? 1 : 0);
  w.u8(s.attack);
  w.u8(s.decay);
  w.u8(s.sustain);
  w.u8(s.release);
  w.u8(static_cast<uint8_t>(s.filter));
  w.u8(s.cutoff);
  w.u8(s.resonance);
  w.u8(s.level);
  w.u8(s.delaySend);
  w.u8(s.reverbSend);
  w.u8(s.choke);
  w.u8(s.poly);
  w.u8(static_cast<uint8_t>(s.lfoShape));
  w.u8(s.lfoRate);
  w.u8(static_cast<uint8_t>(s.lfoTarget));
  w.u8(static_cast<uint8_t>(s.lfoTrigger));
  w.u8(static_cast<uint8_t>(s.lfoDepth));
  w.u8(static_cast<uint8_t>(s.fenvAmount));
  w.u8(s.fenvDecay);
  w.u8(static_cast<uint8_t>(s.velCutoff));
  w.u8(static_cast<uint8_t>(s.tiltXTarget));
  w.u8(static_cast<uint8_t>(s.tiltYTarget));
  w.u8(static_cast<uint8_t>(s.tiltXDepth));
  w.u8(static_cast<uint8_t>(s.tiltYDepth));
}

int8_t percent(Reader& r) {
  const auto v = static_cast<int8_t>(r.u8());
  if (v < -100 || v > 100) r.ok = false;
  return v;
}

ModTarget target(Reader& r) {
  return static_cast<ModTarget>(r.below(static_cast<uint8_t>(ModTarget::kCount)));
}

void readSound(Sound& s, Reader& r, int format) {
  s.sample = r.u8();
  if (s.sample != kNoSample && s.sample >= kProjectSamples) r.ok = false;
  s.pitch = static_cast<int8_t>(r.u8());
  if (s.pitch < -24 || s.pitch > 24) r.ok = false;
  s.fine = static_cast<int8_t>(r.u8());
  if (s.fine < -50 || s.fine > 50) r.ok = false;
  s.start = r.u16();
  s.end = r.u16();
  s.loop = r.u16();
  s.loopMode = static_cast<LoopMode>(r.below(static_cast<uint8_t>(LoopMode::kCount)));
  s.reverse = r.below(2) != 0;
  s.oneShot = r.below(2) != 0;
  s.attack = r.below(128);
  s.decay = r.below(128);
  s.sustain = r.below(128);
  s.release = r.below(128);
  s.filter = static_cast<FilterType>(r.below(static_cast<uint8_t>(FilterType::kCount)));
  s.cutoff = r.below(128);
  s.resonance = r.below(128);
  s.level = r.below(128);
  s.delaySend = r.below(128);
  s.reverbSend = r.below(128);
  s.choke = r.below(5);
  s.poly = r.u8();
  if (s.poly < 1 || s.poly > 4) r.ok = false;
  if (format < 2) {
    // Before modulation: none.
    const Sound plain;
    s.lfoShape = plain.lfoShape;
    s.lfoRate = plain.lfoRate;
    s.lfoTarget = plain.lfoTarget;
    s.lfoTrigger = plain.lfoTrigger;
    s.lfoDepth = plain.lfoDepth;
    s.fenvAmount = plain.fenvAmount;
    s.fenvDecay = plain.fenvDecay;
    s.velCutoff = plain.velCutoff;
    s.tiltXTarget = plain.tiltXTarget;
    s.tiltYTarget = plain.tiltYTarget;
    s.tiltXDepth = plain.tiltXDepth;
    s.tiltYDepth = plain.tiltYDepth;
    return;
  }
  s.lfoShape = static_cast<LfoShape>(r.below(static_cast<uint8_t>(LfoShape::kCount)));
  s.lfoRate = r.below(kLfoRates);
  s.lfoTarget = target(r);
  s.lfoTrigger = static_cast<LfoTrigger>(r.below(static_cast<uint8_t>(LfoTrigger::kCount)));
  s.lfoDepth = percent(r);
  s.fenvAmount = percent(r);
  s.fenvDecay = r.below(128);
  s.velCutoff = percent(r);
  s.tiltXTarget = target(r);
  s.tiltYTarget = target(r);
  s.tiltXDepth = percent(r);
  s.tiltYDepth = percent(r);
}

void writeAll(const Project& p, Writer& w) {
  for (uint8_t b : kMagic) w.u8(b);
  w.u8(kFormat);
  const int nameLen = static_cast<int>(strnlen(p.name, sizeof(p.name) - 1));
  w.u8(static_cast<uint8_t>(nameLen));
  for (int c = 0; c < nameLen; ++c) w.u8(static_cast<uint8_t>(p.name[c]));
  w.u32(p.bpmHundredths);
  w.u8(p.swing);
  w.u8(p.externalClock ? 1 : 0);
  w.u8(p.midiChannel);
  const Mix& m = p.mix;
  for (uint8_t v : {m.delaySync, m.delayFeedback, m.delayTone, m.delayReturn, m.reverbSize,
                    m.reverbDecay, m.reverbDamp, m.reverbReturn, m.master, m.shakeTrack,
                    m.shakeRepeats, m.drive, m.grit}) {
    w.u8(v);
  }
  w.u8(p.chainLength);
  for (int i = 0; i < p.chainLength; ++i) {
    w.u8(p.chain[i].pattern);
    w.u8(p.chain[i].repeats);
  }
  int used = 0;
  for (const SampleSlot& s : p.samples) used += s.used() ? 1 : 0;
  w.u8(static_cast<uint8_t>(used));
  for (int i = 0; i < kProjectSamples; ++i) {
    const SampleSlot& s = p.samples[i];
    if (!s.used()) continue;
    w.u8(static_cast<uint8_t>(i));
    w.u16(s.rate);
    const int len = static_cast<int>(strnlen(s.path, kPathLength - 1));
    w.u8(static_cast<uint8_t>(len));
    for (int c = 0; c < len; ++c) w.u8(static_cast<uint8_t>(s.path[c]));
  }
  for (const auto& pattern : p.lengths) {
    for (uint8_t len : pattern) w.u8(len);
  }
  for (const Track& t : p.tracks) {
    writeSound(t.sound, w);
    w.u8(t.stepTicks);
    w.u8(t.muted ? 1 : 0);
    w.u8(t.solo ? 1 : 0);
    w.u8(t.note);
  }
  w.u16(static_cast<uint16_t>(p.steps.size()));
  for (int i = 0; i < p.steps.size(); ++i) {
    int pattern, track, step;
    const Step& s = p.steps.at(i, pattern, track, step);
    w.u16(StepPool::key(pattern, track, step));
    w.u8(s.velocity);
    w.u8(s.gate);
    w.u8(s.probability);
    w.u8(s.ratchet);
    w.u8(static_cast<uint8_t>(s.nudge));
  }
  w.u16(static_cast<uint16_t>(p.locks.size()));
  for (int i = 0; i < p.locks.size(); ++i) {
    const LockPool::Entry& e = p.locks.at(i);
    w.u16(e.key);
    w.u8(e.param);
    w.u8(e.value);
  }
}

// Reads into `p`, which may be a scratch copy when only checking.
bool readAll(Project& p, Reader& r) {
  for (uint8_t b : kMagic) {
    if (r.u8() != b) return false;
  }
  const int format = r.u8();
  if (format < 1 || format > kFormat) return false;
  const int nameLen = r.u8();
  if (nameLen >= static_cast<int>(sizeof(p.name))) return false;
  for (int c = 0; c < nameLen; ++c) {
    const uint8_t ch = r.u8();
    if (ch < 32) return false;
    p.name[c] = static_cast<char>(ch);
  }
  p.name[nameLen] = '\0';
  p.bpmHundredths = r.u32();
  if (p.bpmHundredths < 2000 || p.bpmHundredths > 30000) return false;
  p.swing = r.u8();
  if (p.swing < 50 || p.swing > 75) return false;
  p.externalClock = r.below(2) != 0;
  p.midiChannel = r.below(16);
  Mix& m = p.mix;
  m.delaySync = r.below(kDelaySyncs);
  for (uint8_t* v : {&m.delayFeedback, &m.delayTone, &m.delayReturn, &m.reverbSize,
                     &m.reverbDecay, &m.reverbDamp, &m.reverbReturn, &m.master}) {
    *v = r.below(128);
  }
  if (format >= 2) {
    m.shakeTrack = r.below(kTracks + 1);
    m.shakeRepeats = r.u8();
    if (m.shakeRepeats < 1 || m.shakeRepeats > kMaxShakeRepeats) return false;
    m.drive = r.below(128);
    m.grit = r.below(128);
  } else {
    m.shakeTrack = Mix{}.shakeTrack;
    m.shakeRepeats = Mix{}.shakeRepeats;
    m.drive = Mix{}.drive;
    m.grit = Mix{}.grit;
  }
  p.chainLength = r.u8();
  if (p.chainLength > kChainLength) return false;
  for (int i = 0; i < p.chainLength; ++i) {
    p.chain[i].pattern = r.below(kPatterns);
    p.chain[i].repeats = r.u8();
    if (p.chain[i].repeats < 1 || p.chain[i].repeats > 16) return false;
  }
  for (SampleSlot& s : p.samples) s = SampleSlot{};
  const int used = r.u8();
  if (used > kProjectSamples) return false;
  for (int n = 0; n < used && r.ok; ++n) {
    const int index = r.below(kProjectSamples);
    SampleSlot& s = p.samples[index];
    if (s.used()) return false;  // twice
    s.rate = r.u16();
    if (!isPoolRate(s.rate)) return false;
    const int len = r.u8();
    if (len == 0 || len >= kPathLength) return false;
    for (int c = 0; c < len; ++c) {
      const uint8_t ch = r.u8();
      if (ch < 32) return false;
      s.path[c] = static_cast<char>(ch);
    }
    s.path[len] = '\0';
  }
  for (auto& pattern : p.lengths) {
    for (uint8_t& len : pattern) {
      len = r.u8();
      if (len < 1 || len > kMaxSteps) return false;
    }
  }
  for (Track& t : p.tracks) {
    readSound(t.sound, r, format);
    t.stepTicks = r.u8();
    if (!validStepTicks(t.stepTicks)) return false;
    t.muted = r.below(2) != 0;
    t.solo = r.below(2) != 0;
    t.note = r.below(128);
  }
  if (!r.ok) return false;

  p.steps.clear();
  const int steps = r.u16();
  if (steps > kStepPoolSize) return false;
  int lastKey = -1;
  for (int i = 0; i < steps && r.ok; ++i) {
    const uint16_t key = r.u16();
    // In order, each once, and every part in range.
    if (key >> 14 || static_cast<int>(key) <= lastKey) return false;
    lastKey = key;
    Step s;
    s.velocity = r.u8();
    s.gate = r.u8();
    s.probability = r.u8();
    s.ratchet = r.u8();
    s.nudge = static_cast<int8_t>(r.u8());
    if (s.velocity < 1 || s.velocity > 127 || s.gate < 1 || s.probability > 100 ||
        s.ratchet < 1 || s.ratchet > 4 || s.nudge < -48 || s.nudge > 48) {
      return false;
    }
    Step* made = p.steps.findOrCreate(key >> 10, (key >> 6) & 15, key & 63);
    if (!made) return false;
    *made = s;
  }
  p.locks.clear();
  const int locks = r.u16();
  if (locks > kLockPoolSize) return false;
  uint32_t lastOrder = 0;
  for (int i = 0; i < locks && r.ok; ++i) {
    const uint16_t key = r.u16();
    // Version 1 had no LFO depth or filter envelope locks.
    const uint8_t param = r.below(format >= 2 ? static_cast<uint8_t>(Param::kCount)
                                              : static_cast<uint8_t>(Param::LfoDepth));
    const uint8_t value = r.u8();
    const uint32_t order = (static_cast<uint32_t>(key) << 8) | param;
    if (key >> 14 || (i > 0 && order <= lastOrder)) return false;
    if (value > lockMax(static_cast<Param>(param))) return false;
    lastOrder = order;
    if (!p.locks.set(key >> 10, (key >> 6) & 15, key & 63, static_cast<Param>(param), value)) {
      return false;
    }
  }
  return r.ok && r.n == r.size;
}

}  // namespace

int encodeProject(const Project& project, uint8_t* out, int capacity) {
  Writer count{nullptr};
  writeAll(project, count);
  if (out && capacity >= count.n) {
    Writer w{out};
    writeAll(project, w);
  }
  return count.n;
}

bool decodeProject(const uint8_t* data, int size, Project* out) {
  Reader r{data, size};
  if (out) return readAll(*out, r);
  // Checking only: a scratch project, too big for a task's stack.
  static Project* scratch = nullptr;
  if (!scratch) scratch = new Project;
  return readAll(*scratch, r);
}

}  // namespace sistra
