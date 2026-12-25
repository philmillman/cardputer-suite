#include "seq/project.h"

#include <algorithm>

namespace seq {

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

const Step* StepPool::find(uint8_t pattern, uint8_t track, uint8_t step) const {
  const uint16_t key = makeKey(pattern, track, step);
  const int i = lowerBound(key);
  return (i < size_ && keys_[i] == key) ? &steps_[i] : nullptr;
}

Step* StepPool::find(uint8_t pattern, uint8_t track, uint8_t step) {
  return const_cast<Step*>(static_cast<const StepPool*>(this)->find(pattern, track, step));
}

Step* StepPool::findOrCreate(uint8_t pattern, uint8_t track, uint8_t step) {
  const uint16_t key = makeKey(pattern, track, step);
  const int i = lowerBound(key);
  if (i < size_ && keys_[i] == key) return &steps_[i];
  if (size_ == kStepPoolSize) return nullptr;
  for (int j = size_; j > i; --j) {
    keys_[j] = keys_[j - 1];
    steps_[j] = steps_[j - 1];
  }
  keys_[i] = key;
  steps_[i] = Step{};
  ++size_;
  return &steps_[i];
}

void StepPool::removeAt(int index) {
  for (int j = index; j + 1 < size_; ++j) {
    keys_[j] = keys_[j + 1];
    steps_[j] = steps_[j + 1];
  }
  --size_;
}

void StepPool::erase(uint8_t pattern, uint8_t track, uint8_t step) {
  const uint16_t key = makeKey(pattern, track, step);
  const int i = lowerBound(key);
  if (i < size_ && keys_[i] == key) removeAt(i);
}

void StepPool::clearPattern(uint8_t pattern) {
  const uint16_t first = makeKey(pattern, 0, 0);
  const int start = lowerBound(first);
  int end = start;
  while (end < size_ && (keys_[end] >> 9) == pattern) ++end;
  const int removed = end - start;
  for (int j = end; j < size_; ++j) {
    keys_[j - removed] = keys_[j];
    steps_[j - removed] = steps_[j];
  }
  size_ -= removed;
}

int StepPool::countPattern(uint8_t pattern) const {
  const uint16_t first = makeKey(pattern, 0, 0);
  int end = lowerBound(first);
  const int start = end;
  while (end < size_ && (keys_[end] >> 9) == pattern) ++end;
  return end - start;
}

int CcMod::valueAt(float level) const {
  float v;
  if (bipolar) {
    v = static_cast<float>(low) + static_cast<float>(depth) * (2.0f * level - 1.0f);
  } else {
    v = static_cast<float>(low) + (static_cast<float>(high) - static_cast<float>(low)) * level;
  }
  return std::clamp(static_cast<int>(v + 0.5f), 0, 127);
}

void CcMod::setBipolar(bool on) {
  if (on == bipolar) return;
  if (on) {
    const int centre = (low + high + 1) / 2;
    depth = static_cast<int8_t>(std::clamp((high - low) / 2, -kMaxDepth, kMaxDepth));
    low = static_cast<uint8_t>(centre);
  } else {
    const int centre = low;
    low = static_cast<uint8_t>(std::clamp(centre - depth, 0, 127));
    high = static_cast<uint8_t>(std::clamp(centre + depth, 0, 127));
    depth = 0;
  }
  bipolar = on;
}

Project::Project() { reset(); }

void Project::reset() {
  steps.clear();
  for (int t = 0; t < kTracks; ++t) {
    tracks[t] = Track{};
    tracks[t].channel = static_cast<uint8_t>(t);
  }
  for (ChainEntry& e : chain) e = ChainEntry{};
  chainLength = 0;
  bpmHundredths = 12000;
  swing = kMinSwing;
  internalPreset = 0;
  fxCustom = false;
  fxName[0] = '\0';
  fx = synth::FxSettings{};
  externalClock = false;
  for (int p = 0; p < kPatterns; ++p) {
    patternTicks[p] = kPpqn * 4;
    for (int t = 0; t < kTracks; ++t) lengths[p][t] = 16;
  }
}

bool Project::toggleNote(uint8_t pattern, uint8_t track, uint8_t step, uint8_t note) {
  Step* s = steps.find(pattern, track, step);
  if (s) {
    for (int i = 0; i < s->count; ++i) {
      if (s->notes[i] != note) continue;
      for (int j = i; j + 1 < s->count; ++j) s->notes[j] = s->notes[j + 1];
      --s->count;
      if (s->count == 0) steps.erase(pattern, track, step);
      return true;
    }
  } else {
    s = steps.findOrCreate(pattern, track, step);
    if (!s) return false;
  }
  if (s->count == kChordNotes) return false;
  s->notes[s->count++] = note;
  return true;
}

bool Project::addNote(uint8_t pattern, uint8_t track, uint8_t step, uint8_t note) {
  Step* s = steps.findOrCreate(pattern, track, step);
  if (!s) return false;
  for (int i = 0; i < s->count; ++i) {
    if (s->notes[i] == note) return true;
  }
  if (s->count == kChordNotes) return false;
  s->notes[s->count++] = note;
  return true;
}

bool Project::copyPattern(uint8_t from, uint8_t to) {
  if (from >= kPatterns || to >= kPatterns) return false;
  if (from == to) return true;
  if (steps.size() - steps.countPattern(to) + steps.countPattern(from) > kStepPoolSize) {
    return false;
  }
  steps.clearPattern(to);
  for (uint8_t t = 0; t < kTracks; ++t) {
    for (uint8_t i = 0; i < kMaxSteps; ++i) {
      const Step* src = steps.find(from, t, i);
      if (!src) continue;
      const Step copy = *src;  // findOrCreate moves the pool around
      Step* dst = steps.findOrCreate(to, t, i);
      if (dst) *dst = copy;
    }
    lengths[to][t] = lengths[from][t];
  }
  patternTicks[to] = patternTicks[from];
  return true;
}

bool Project::silenced(int track) const {
  if (tracks[track].muted) return true;
  if (tracks[track].solo) return false;
  for (const Track& t : tracks) {
    if (t.solo) return true;
  }
  return false;
}

}  // namespace seq
