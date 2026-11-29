#include "sistra/project.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace sistra {
namespace {

constexpr const char* kParamNames[] = {"Pitch",  "Start",   "Cutoff",    "Reso",
                                       "Level",  "Delay",   "Reverb",    "Sample",
                                       "Reverse", "LFO depth", "Filt env"};
static_assert(sizeof(kParamNames) / sizeof(kParamNames[0]) == static_cast<int>(Param::kCount),
              "a name per parameter");

struct DelaySync {
  const char* name;
  uint16_t ticks;
};
constexpr DelaySync kDelaySyncTable[kDelaySyncs] = {
    {"1/32", 12}, {"1/16", 24}, {"1/8T", 32}, {"3/16", 72},
    {"1/8", 48},  {"1/4T", 64}, {"1/4", 96},  {"3/8", 144},
};

}  // namespace

// ---- Steps ----

int StepPool::lowerBound(uint16_t key) const {
  int lo = 0;
  int hi = size_;
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    if (keys_[mid] < key) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo;
}

Step* StepPool::find(int pattern, int track, int step) {
  const uint16_t k = key(pattern, track, step);
  const int i = lowerBound(k);
  return i < size_ && keys_[i] == k ? &steps_[i] : nullptr;
}

const Step* StepPool::find(int pattern, int track, int step) const {
  return const_cast<StepPool*>(this)->find(pattern, track, step);
}

bool StepPool::insertAt(int index, uint16_t key, const Step& step) {
  if (size_ >= kStepPoolSize) return false;
  for (int i = size_; i > index; --i) {
    keys_[i] = keys_[i - 1];
    steps_[i] = steps_[i - 1];
  }
  keys_[index] = key;
  steps_[index] = step;
  ++size_;
  return true;
}

Step* StepPool::findOrCreate(int pattern, int track, int step) {
  const uint16_t k = key(pattern, track, step);
  const int i = lowerBound(k);
  if (i < size_ && keys_[i] == k) return &steps_[i];
  if (!insertAt(i, k, Step{})) return nullptr;
  return &steps_[i];
}

void StepPool::removeAt(int index) {
  for (int i = index; i + 1 < size_; ++i) {
    keys_[i] = keys_[i + 1];
    steps_[i] = steps_[i + 1];
  }
  --size_;
}

void StepPool::erase(int pattern, int track, int step) {
  const uint16_t k = key(pattern, track, step);
  const int i = lowerBound(k);
  if (i < size_ && keys_[i] == k) removeAt(i);
}

void StepPool::clearTrack(int pattern, int track) {
  const int from = lowerBound(key(pattern, track, 0));
  int to = from;
  while (to < size_ && keys_[to] < key(pattern, track, 0) + 64) ++to;
  const int n = to - from;
  for (int i = from; i + n < size_; ++i) {
    keys_[i] = keys_[i + n];
    steps_[i] = steps_[i + n];
  }
  size_ -= n;
}

void StepPool::clearPattern(int pattern) {
  for (int t = 0; t < kTracks; ++t) clearTrack(pattern, t);
}

void StepPool::copyPattern(int from, int to) {
  if (from == to) return;
  clearPattern(to);
  for (int i = 0; i < size_; ++i) {
    int p, t, s;
    const Step step = at(i, p, t, s);
    if (p != from) continue;
    Step* made = findOrCreate(to, t, s);
    if (!made) return;
    *made = step;
    // Inserting may have moved what's at i; find our place again.
    i = lowerBound(key(from, t, s));
  }
}

const Step& StepPool::at(int i, int& pattern, int& track, int& step) const {
  pattern = keys_[i] >> 10;
  track = (keys_[i] >> 6) & 15;
  step = keys_[i] & 63;
  return steps_[i];
}

// ---- Locks ----

const char* paramName(Param p) {
  const int i = static_cast<int>(p);
  return i < static_cast<int>(Param::kCount) ? kParamNames[i] : "?";
}

uint8_t lockMax(Param p) {
  switch (p) {
    case Param::Pitch: return 112;  // +48
    case Param::Start: return 255;
    case Param::Sample: return kProjectSamples - 1;
    case Param::Reverse: return 1;
    case Param::LfoDepth:
    case Param::FenvAmount: return 200;  // +100
    default: return 127;
  }
}

uint8_t lockDefault(const Track& track, Param p) {
  const Sound& s = track.sound;
  switch (p) {
    case Param::Pitch: return static_cast<uint8_t>(64 + s.pitch);
    case Param::Start: return static_cast<uint8_t>(s.start >> 8);
    case Param::Cutoff: return s.cutoff;
    case Param::Resonance: return s.resonance;
    case Param::Level: return s.level;
    case Param::DelaySend: return s.delaySend;
    case Param::ReverbSend: return s.reverbSend;
    case Param::Sample: return s.sample == kNoSample ? 0 : s.sample;
    case Param::Reverse: return s.reverse ? 1 : 0;
    case Param::LfoDepth: return static_cast<uint8_t>(100 + s.lfoDepth);
    case Param::FenvAmount: return static_cast<uint8_t>(100 + s.fenvAmount);
    default: return 0;
  }
}

int LockPool::lowerBound(uint32_t o) const {
  int lo = 0;
  int hi = size_;
  while (lo < hi) {
    const int mid = (lo + hi) / 2;
    if (order(entries_[mid].key, entries_[mid].param) < o) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo;
}

int LockPool::get(int pattern, int track, int step, Param p) const {
  const uint16_t k = StepPool::key(pattern, track, step);
  const int i = lowerBound(order(k, static_cast<uint8_t>(p)));
  if (i < size_ && entries_[i].key == k && entries_[i].param == static_cast<uint8_t>(p)) {
    return entries_[i].value;
  }
  return -1;
}

bool LockPool::set(int pattern, int track, int step, Param p, uint8_t value) {
  const uint16_t k = StepPool::key(pattern, track, step);
  const uint8_t param = static_cast<uint8_t>(p);
  const int i = lowerBound(order(k, param));
  if (i < size_ && entries_[i].key == k && entries_[i].param == param) {
    entries_[i].value = value;
    return true;
  }
  if (size_ >= kLockPoolSize) return false;
  for (int j = size_; j > i; --j) entries_[j] = entries_[j - 1];
  entries_[i] = Entry{k, param, value};
  ++size_;
  return true;
}

void LockPool::erase(int pattern, int track, int step, Param p) {
  const uint16_t k = StepPool::key(pattern, track, step);
  const int i = lowerBound(order(k, static_cast<uint8_t>(p)));
  if (i < size_ && entries_[i].key == k && entries_[i].param == static_cast<uint8_t>(p)) {
    for (int j = i; j + 1 < size_; ++j) entries_[j] = entries_[j + 1];
    --size_;
  }
}

void LockPool::eraseStep(int pattern, int track, int step) {
  const uint16_t k = StepPool::key(pattern, track, step);
  const int from = lowerBound(order(k, 0));
  int to = from;
  while (to < size_ && entries_[to].key == k) ++to;
  const int n = to - from;
  for (int j = from; j + n < size_; ++j) entries_[j] = entries_[j + n];
  size_ -= n;
}

void LockPool::clearTrack(int pattern, int track) {
  const uint16_t first = StepPool::key(pattern, track, 0);
  const int from = lowerBound(order(first, 0));
  int to = from;
  while (to < size_ && entries_[to].key < first + 64) ++to;
  const int n = to - from;
  for (int j = from; j + n < size_; ++j) entries_[j] = entries_[j + n];
  size_ -= n;
}

void LockPool::clearPattern(int pattern) {
  for (int t = 0; t < kTracks; ++t) clearTrack(pattern, t);
}

void LockPool::copyPattern(int from, int to) {
  if (from == to) return;
  clearPattern(to);
  for (int i = 0; i < size_; ++i) {
    const Entry e = entries_[i];
    if ((e.key >> 10) != from) continue;
    const int t = (e.key >> 6) & 15;
    const int s = e.key & 63;
    if (!set(to, t, s, static_cast<Param>(e.param), e.value)) return;
    i = lowerBound(order(e.key, e.param));
  }
}

bool LockPool::any(int pattern, int track, int step) const {
  const uint16_t k = StepPool::key(pattern, track, step);
  const int i = lowerBound(order(k, 0));
  return i < size_ && entries_[i].key == k;
}

void LockPool::forStep(int pattern, int track, int step, int16_t* out) const {
  for (int p = 0; p < static_cast<int>(Param::kCount); ++p) out[p] = -1;
  const uint16_t k = StepPool::key(pattern, track, step);
  for (int i = lowerBound(order(k, 0)); i < size_ && entries_[i].key == k; ++i) {
    if (entries_[i].param < static_cast<uint8_t>(Param::kCount)) {
      out[entries_[i].param] = entries_[i].value;
    }
  }
}

// ---- Project ----

const char* delaySyncName(int index) {
  return index >= 0 && index < kDelaySyncs ? kDelaySyncTable[index].name : "?";
}

uint16_t delaySyncTicks(int index) {
  return index >= 0 && index < kDelaySyncs ? kDelaySyncTable[index].ticks : 48;
}

void Project::reset() {
  name[0] = '\0';
  for (int t = 0; t < kTracks; ++t) tracks[t] = Track{};
  for (SampleSlot& s : samples) s = SampleSlot{};
  for (auto& pattern : lengths) {
    for (uint8_t& len : pattern) len = kDefaultLength;
  }
  bpmHundredths = 12000;
  swing = 50;
  externalClock = false;
  midiChannel = 9;
  mix = Mix{};
  chainLength = 0;
  steps.clear();
  locks.clear();
}

int Project::slotFor(const char* path, uint16_t rate) {
  for (int i = 0; i < kProjectSamples; ++i) {
    if (samples[i].used() && samples[i].rate == rate && std::strcmp(samples[i].path, path) == 0) {
      return i;
    }
  }
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < kProjectSamples; ++i) {
      if (!samples[i].used()) {
        std::snprintf(samples[i].path, sizeof(samples[i].path), "%s", path);
        samples[i].rate = rate;
        return i;
      }
    }
    dropUnusedSlots();
  }
  return -1;
}

void Project::dropUnusedSlots() {
  bool used[kProjectSamples] = {};
  for (const Track& t : tracks) {
    if (t.sound.sample < kProjectSamples) used[t.sound.sample] = true;
  }
  for (int i = 0; i < locks.size(); ++i) {
    const LockPool::Entry& e = locks.at(i);
    if (e.param == static_cast<uint8_t>(Param::Sample) && e.value < kProjectSamples) {
      used[e.value] = true;
    }
  }
  for (int i = 0; i < kProjectSamples; ++i) {
    if (!used[i]) samples[i] = SampleSlot{};
  }
}

uint32_t Project::patternTicks(int pattern) const {
  uint32_t longest = 0;
  for (int t = 0; t < kTracks; ++t) {
    const uint32_t ticks = static_cast<uint32_t>(lengths[pattern][t]) * tracks[t].stepTicks;
    if (ticks > longest) longest = ticks;
  }
  return longest ? longest : kDefaultLength * kDefaultStepTicks;
}

float envelopeMs(uint8_t value) {
  if (value == 0) return 0.0f;
  // 1ms at 1, 10s at 127.
  return std::pow(10000.0f, static_cast<float>(value - 1) / 126.0f);
}

float cutoffHz(uint8_t value) {
  return 20.0f * std::pow(800.0f, static_cast<float>(value) / 127.0f);
}

namespace {

// The synced rates' cycle, in ticks at 96 a beat; then the free ones, in Hz.
constexpr uint16_t kSyncedTicks[kSyncedLfoRates] = {24, 48, 96, 192, 384, 768, 1536, 3072};
constexpr float kFreeHz[kLfoRates - kSyncedLfoRates] = {0.1f, 0.25f, 0.5f, 1.0f,
                                                        2.0f, 4.0f,  8.0f, 16.0f};
constexpr const char* kLfoRateNames[kLfoRates] = {
    "1/16",   "1/8",     "1/4",    "1/2",   "1 bar",  "2 bars", "4 bars", "8 bars",
    "0.1 Hz", "0.25 Hz", "0.5 Hz", "1 Hz",  "2 Hz",   "4 Hz",   "8 Hz",   "16 Hz"};

}  // namespace

const char* lfoRateName(int index) {
  return index >= 0 && index < kLfoRates ? kLfoRateNames[index] : "?";
}

float lfoRateHz(int index, float bpm) {
  if (index < 0 || index >= kLfoRates) return 0.0f;
  if (index >= kSyncedLfoRates) return kFreeHz[index - kSyncedLfoRates];
  // Ticks a second over ticks a cycle.
  return bpm / 60.0f * static_cast<float>(kPpqn) / static_cast<float>(kSyncedTicks[index]);
}

VoiceMod modFor(const Sound& s, int lfoDepth, int fenvAmount, float bpm) {
  VoiceMod m;
  m.shape = s.lfoShape;
  m.trigger = s.lfoTrigger;
  m.lfoTarget = s.lfoTarget;
  m.lfoDepth = static_cast<int8_t>(lfoDepth < -100 ? -100 : (lfoDepth > 100 ? 100 : lfoDepth));
  const float centiHz = lfoRateHz(s.lfoRate, bpm) * 100.0f + 0.5f;
  m.lfoCentiHz = static_cast<uint16_t>(centiHz > 65535.0f ? 65535.0f : centiHz);
  m.tiltXTarget = s.tiltXTarget;
  m.tiltYTarget = s.tiltYTarget;
  m.tiltXDepth = s.tiltXDepth;
  m.tiltYDepth = s.tiltYDepth;
  m.fenvAmount =
      static_cast<int8_t>(fenvAmount < -100 ? -100 : (fenvAmount > 100 ? 100 : fenvAmount));
  m.fenvDecayMs = static_cast<uint16_t>(envelopeMs(s.fenvDecay) + 0.5f);
  return m;
}

VoiceParams voiceFor(const Project& project, int track, const int16_t* locks,
                     const SampleRef* samples, uint8_t velocity, int extraSemitones) {
  const Sound& s = project.tracks[track].sound;
  auto lock = [&](Param p, int fallback) {
    const int v = locks ? locks[static_cast<int>(p)] : -1;
    return v >= 0 ? v : fallback;
  };
  VoiceParams p;
  const int slot = lock(Param::Sample, s.sample == kNoSample ? -1 : s.sample);
  if (slot >= 0 && slot < kProjectSamples && samples) p.sample = samples[slot];
  const int pitch = lock(Param::Pitch, 64 + s.pitch) - 64 + extraSemitones;
  p.pitch = std::pow(2.0f, (static_cast<float>(pitch) + static_cast<float>(s.fine) * 0.01f) /
                               12.0f);
  const int startLock = lock(Param::Start, -1);
  p.start = startLock >= 0 ? static_cast<float>(startLock) / 256.0f
                           : static_cast<float>(s.start) / 65536.0f;
  p.end = static_cast<float>(s.end) / 65535.0f;
  if (p.end <= p.start) p.end = 1.0f;
  p.loop = static_cast<float>(s.loop) / 65535.0f;
  p.loopMode = s.loopMode;
  p.reverse = lock(Param::Reverse, s.reverse ? 1 : 0) != 0;
  p.oneShot = s.oneShot;
  p.attackMs = envelopeMs(s.attack);
  p.decayMs = envelopeMs(s.decay);
  p.sustain = static_cast<float>(s.sustain) / 127.0f;
  p.releaseMs = envelopeMs(s.release);
  p.filter = s.filter;
  p.cutoffHz = cutoffHz(static_cast<uint8_t>(lock(Param::Cutoff, s.cutoff)));
  if (s.velCutoff != 0) {
    // Harder hits open the filter (or, below 0, close it), from where the cutoff is set.
    const float octaves = static_cast<float>(s.velCutoff) * 0.01f * kModCutoffOctaves *
                          static_cast<float>(velocity) / 127.0f;
    p.cutoffHz *= std::exp2(octaves);
  }
  p.resonance = static_cast<float>(lock(Param::Resonance, s.resonance)) / 127.0f;
  const float level = static_cast<float>(lock(Param::Level, s.level)) / 127.0f;
  const float vel = static_cast<float>(velocity) / 127.0f;
  p.gain = level * level * vel;
  p.delaySend = static_cast<float>(lock(Param::DelaySend, s.delaySend)) / 127.0f;
  p.reverbSend = static_cast<float>(lock(Param::ReverbSend, s.reverbSend)) / 127.0f;
  p.mod = modFor(s, lock(Param::LfoDepth, 100 + s.lfoDepth) - 100,
                 lock(Param::FenvAmount, 100 + s.fenvAmount) - 100,
                 static_cast<float>(project.bpmHundredths) / 100.0f);
  return p;
}

}  // namespace sistra
