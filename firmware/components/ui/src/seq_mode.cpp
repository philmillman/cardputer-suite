#include "ui/seq_mode.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "seq/project_io.h"
#include "synth/macros.h"
#include "synth/params.h"
#include "ui/guitar_synth.h"
#include "ui/profiles.h"

namespace ui {
namespace {

constexpr int kDivisions[kDivisionCount] = {12, 16, 24, 32, 48, 64, 96, 192};

}  // namespace

const char* outputName(uint8_t profile) { return profiles().at(profile).name; }

int divisionTicks(int index) { return kDivisions[std::clamp(index, 0, kDivisionCount - 1)]; }

int divisionIndex(int ticks) {
  for (int i = 0; i < kDivisionCount; ++i) {
    if (kDivisions[i] >= ticks) return i;
  }
  return kDivisionCount - 1;
}

void formatDivision(int ticks, char* out, int size) {
  static const char* const kNames[kDivisionCount] = {"1/32", "1/16T", "1/16", "1/8T",
                                                     "1/8",  "1/4T",  "1/4",  "1/2"};
  for (int i = 0; i < kDivisionCount; ++i) {
    if (kDivisions[i] == ticks) {
      std::snprintf(out, static_cast<size_t>(size), "%s", kNames[i]);
      return;
    }
  }
  std::snprintf(out, static_cast<size_t>(size), "%d ticks", ticks);
}

SeqMode::SeqMode(seq::Project& project, seq::Sequencer& sequencer, SeqBackend& backend)
    : project_(project), sequencer_(sequencer), backend_(backend) {
  for (uint8_t& note : entryNote_) note = 60;
}

void SeqMode::begin() {
  if (!loadSlot(0)) newProject();
  dirty_ = false;
}

void SeqMode::applyProject() {
  Lock lock(*this);
  sequencer_.setClockSource(project_.externalClock ? seq::ClockSource::External
                                                   : seq::ClockSource::Internal);
  sequencer_.setLiveTrack(static_cast<uint8_t>(track_));
  applySynth();
}

bool SynthSetup::Part::operator==(const Part& o) const {
  return used == o.used && preset == o.preset && voices == o.voices && level == o.level &&
         (!used || (synth::samePatch(patch, o.patch) && synth::sameMod(mod, o.mod)));
}

bool SynthSetup::operator==(const SynthSetup& o) const {
  for (int i = 0; i < 16; ++i) {
    if (!(parts[i] == o.parts[i])) return false;
  }
  return fxPreset == o.fxPreset && synth::sameFx(fx, o.fx);
}

void SeqMode::synthSetup(SynthSetup& setup) const {
  setup = SynthSetup{};
  setup.fxPreset = project_.internalPreset;
  setup.fx = project_.fxCustom ? project_.fx : synth::factoryPreset(project_.internalPreset).fx;
  // Backwards, so the lowest track on a shared channel is the one that sticks.
  for (int i = seq::kTracks - 1; i >= 0; --i) {
    const seq::Track& t = project_.tracks[i];
    if (!profiles().internal(t.profile)) continue;
    SynthSetup::Part& part = setup.parts[t.channel & 15];
    part.used = true;
    part.preset = t.synthCustom ? -1 : static_cast<int8_t>(t.synthPreset);
    part.patch = t.synthCustom ? t.synthPatch : synth::factoryPreset(t.synthPreset).patches[0];
    part.mod = t.synthCustom ? t.synthMod : synth::factoryPreset(t.synthPreset).mod;
    part.voices = t.synthVoices;
    part.level = t.synthLevel;
  }
}

int SeqMode::synthSoundTrack(int track) const {
  const seq::Track& t = project_.tracks[track];
  if (!profiles().internal(t.profile)) return -1;
  for (int i = 0; i < track; ++i) {
    const seq::Track& other = project_.tracks[i];
    if (profiles().internal(other.profile) && other.channel == t.channel) return i;
  }
  return track;
}

void SeqMode::applySynth() {
  Lock lock(*this);
  static SynthSetup setup;  // UI task only; too big for its stack
  synthSetup(setup);
  backend_.setSynth(setup);
}

void SeqMode::setTrack(int track) {
  Lock lock(*this);
  track_ = std::clamp(track, 0, seq::kTracks - 1);
  recorder_.reset();
  sequencer_.setLiveTrack(static_cast<uint8_t>(track_));
}

// ---- Transport ----

void SeqMode::togglePlay() {
  Lock lock(*this);
  if (sequencer_.playing()) {
    sequencer_.stop();
    recorder_.reset();
  } else {
    sequencer_.start();
  }
}

void SeqMode::tap() {
  Lock lock(*this);
  sequencer_.tapTempo(backend_.nowMicros());
  dirty_ = true;
}

void SeqMode::setBpm(int hundredths) {
  Lock lock(*this);
  project_.bpmHundredths = static_cast<uint32_t>(std::clamp(hundredths, 2000, 30000));
  dirty_ = true;
}

void SeqMode::setExternalClock(bool external) {
  Lock lock(*this);
  project_.externalClock = external;
  sequencer_.setClockSource(external ? seq::ClockSource::External
                                     : seq::ClockSource::Internal);
  dirty_ = true;
}

void SeqMode::queuePattern(int pattern) {
  Lock lock(*this);
  sequencer_.queuePattern(static_cast<uint8_t>((pattern + seq::kPatterns) % seq::kPatterns));
}

// ---- Editing ----

const seq::Step* SeqMode::step(int index) const {
  return project_.steps.find(static_cast<uint8_t>(pattern()), static_cast<uint8_t>(track_),
                             static_cast<uint8_t>(index));
}

void SeqMode::toggleStep(int index) {
  Lock lock(*this);
  const auto p = static_cast<uint8_t>(pattern());
  const auto t = static_cast<uint8_t>(track_);
  const auto i = static_cast<uint8_t>(index);
  if (project_.steps.find(p, t, i)) {
    project_.steps.erase(p, t, i);
  } else {
    project_.addNote(p, t, i, entryNote_[track_]);
  }
  dirty_ = true;
}

void SeqMode::toggleNote(int index, uint8_t note) {
  Lock lock(*this);
  project_.toggleNote(static_cast<uint8_t>(pattern()), static_cast<uint8_t>(track_),
                      static_cast<uint8_t>(index), note);
  entryNote_[track_] = note;
  dirty_ = true;
}

void SeqMode::clearStep(int index) {
  Lock lock(*this);
  project_.steps.erase(static_cast<uint8_t>(pattern()), static_cast<uint8_t>(track_),
                       static_cast<uint8_t>(index));
  dirty_ = true;
}

void SeqMode::changeStep(int index, StepParam param, int delta) {
  Lock lock(*this);
  seq::Step* s = project_.steps.find(static_cast<uint8_t>(pattern()),
                                     static_cast<uint8_t>(track_), static_cast<uint8_t>(index));
  if (!s) return;
  switch (param) {
    case StepParam::Note: {
      // The whole chord moves, and only if every note stays in range.
      for (int i = 0; i < s->count; ++i) {
        const int moved = s->notes[i] + delta;
        if (moved < 0 || moved > 127) return;
      }
      for (int i = 0; i < s->count; ++i) s->notes[i] = static_cast<uint8_t>(s->notes[i] + delta);
      entryNote_[track_] = s->notes[0];
      break;
    }
    case StepParam::Velocity:
      s->velocity = static_cast<uint8_t>(std::clamp(s->velocity + delta, 1, 127));
      break;
    case StepParam::Gate:
      s->gate = static_cast<uint8_t>(std::clamp(s->gate + delta * 5, 5, 200));
      break;
    case StepParam::Probability:
      s->probability = static_cast<uint8_t>(std::clamp(s->probability + delta * 5, 0, 100));
      break;
    case StepParam::Ratchet:
      s->ratchet = static_cast<uint8_t>(std::clamp(s->ratchet + delta, 1, 8));
      break;
  }
  dirty_ = true;
}

void SeqMode::clearPattern() {
  Lock lock(*this);
  project_.steps.clearPattern(static_cast<uint8_t>(pattern()));
  dirty_ = true;
}

bool SeqMode::copyPatternTo(int to) {
  Lock lock(*this);
  if (to < 0 || to >= seq::kPatterns || to == pattern()) return false;
  if (!project_.copyPattern(static_cast<uint8_t>(pattern()), static_cast<uint8_t>(to))) {
    return false;
  }
  dirty_ = true;
  return true;
}

bool SeqMode::patternEmpty(int pattern) {
  Lock lock(*this);
  return project_.steps.countPattern(static_cast<uint8_t>(pattern)) == 0;
}

void SeqMode::setSwing(int percent) {
  Lock lock(*this);
  project_.swing = static_cast<uint8_t>(std::clamp<int>(percent, seq::kMinSwing, seq::kMaxSwing));
  dirty_ = true;
}

void SeqMode::toggleMute(int track) {
  Lock lock(*this);
  project_.tracks[track].muted = !project_.tracks[track].muted;
  dirty_ = true;
}

void SeqMode::toggleSolo(int track) {
  Lock lock(*this);
  project_.tracks[track].solo = !project_.tracks[track].solo;
  dirty_ = true;
}

bool SeqMode::anySolo() const {
  for (const seq::Track& t : project_.tracks) {
    if (t.solo) return true;
  }
  return false;
}

void SeqMode::setInternalPreset(int index) {
  Lock lock(*this);
  project_.internalPreset = static_cast<uint8_t>(index);
  project_.fxCustom = false;
  project_.fxName[0] = '\0';
  applySynth();
  dirty_ = true;
}

// ---- Synth sounds ----

namespace {
synth::Preset gHeard;  // a user preset with its macros applied; UI task only
}  // namespace

int SeqMode::soundCount() const {
  return synth::kFactoryPresets + (library_ ? library_->userCount() : 0);
}

bool SeqMode::userAt(int position, int& slot) const {
  if (!library_ || position < synth::kFactoryPresets) return false;
  int k = position - synth::kFactoryPresets;
  for (int i = 0; i < kUserPresets; ++i) {
    if (!library_->user(i).used) continue;
    if (k-- == 0) {
      slot = i;
      return true;
    }
  }
  return false;
}

int SeqMode::soundPosition(bool custom, uint8_t factory, const char* name) const {
  if (!custom) return factory < synth::kFactoryPresets ? factory : 0;
  if (!library_) return -1;
  int position = synth::kFactoryPresets;
  for (int i = 0; i < kUserPresets; ++i) {
    const UserPreset& u = library_->user(i);
    if (!u.used) continue;
    if (std::strcmp(u.name, name) == 0) return position;
    ++position;
  }
  return -1;
}

namespace {
// From `position` (-1: a sound in the project that's no preset now) `direction` steps.
int stepPosition(int position, int direction, int count) {
  if (position < 0) return direction > 0 ? 0 : count - 1;
  return ((position + direction) % count + count) % count;
}
}  // namespace

void SeqMode::stepTrackSound(int track, int direction) {
  if (direction == 0 || track < 0 || track >= seq::kTracks) return;
  Lock lock(*this);
  seq::Track& t = project_.tracks[track];
  const int next =
      stepPosition(soundPosition(t.synthCustom, t.synthPreset, t.synthName), direction, soundCount());
  int slot = 0;
  if (userAt(next, slot)) {
    const UserPreset& u = library_->user(slot);
    synth::applyMacros(u.preset, u.macros, gHeard);
    t.synthCustom = true;
    std::snprintf(t.synthName, sizeof(t.synthName), "%s", u.name);
    // The Sequencer plays one patch per track: the first string's, with the preset's
    // modulation.
    t.synthPatch = gHeard.patches[0];
    t.synthMod = u.preset.mod;
  } else {
    t.synthCustom = false;
    t.synthName[0] = '\0';
    t.synthPreset = static_cast<uint8_t>(next);
  }
  applySynth();
  dirty_ = true;
}

void SeqMode::stepSynthFx(int direction) {
  if (direction == 0) return;
  Lock lock(*this);
  seq::Project& p = project_;
  const int next =
      stepPosition(soundPosition(p.fxCustom, p.internalPreset, p.fxName), direction, soundCount());
  int slot = 0;
  if (userAt(next, slot)) {
    const UserPreset& u = library_->user(slot);
    synth::applyMacros(u.preset, u.macros, gHeard);
    p.fxCustom = true;
    std::snprintf(p.fxName, sizeof(p.fxName), "%s", u.name);
    p.fx = gHeard.fx;
    applySynth();
    dirty_ = true;
  } else {
    setInternalPreset(next);
  }
}

const char* SeqMode::trackSoundName(int track) const {
  const seq::Track& t = project_.tracks[std::clamp(track, 0, seq::kTracks - 1)];
  return t.synthCustom ? t.synthName : synth::factoryPreset(t.synthPreset).name;
}

const char* SeqMode::synthFxName() const {
  return project_.fxCustom ? project_.fxName : synth::factoryPreset(project_.internalPreset).name;
}

// ---- Live ----

void SeqMode::liveInput(const midi::Event& e) {
  Lock lock(*this);
  const bool record = recording_ && sequencer_.playing();
  const auto t = static_cast<uint8_t>(track_);
  if (e.isNoteOn()) {
    if (record) {
      recorder_.noteOn(project_, static_cast<uint8_t>(pattern()), t, sequencer_.trackTick(t),
                       e.d1, e.d2);
      dirty_ = true;
    }
    sequencer_.liveNoteOn(e.d1, e.d2);
  } else if (e.isNoteOff()) {
    if (record) recorder_.noteOff(project_, e.d1, sequencer_.trackTick(t));
    sequencer_.liveNoteOff(e.d1);
  }
}

void SeqMode::setRecording(bool on) {
  Lock lock(*this);
  recording_ = on;
  recorder_.reset();
}

bool SeqMode::channelInternal(uint8_t channel) const {
  for (const seq::Track& t : project_.tracks) {
    if (profiles().internal(t.profile) && t.channel == channel) return true;
  }
  return false;
}

// ---- Files ----

bool SeqMode::takeDirty() {
  const bool d = dirty_;
  dirty_ = false;
  return d;
}

int cleanProjectName(const char* text, char* out, int size) {
  int n = 0;
  const int limit = size - 1 < kSdNameLength ? size - 1 : kSdNameLength;
  for (int i = 0; text[i] && n < limit; ++i) {
    const char c = text[i];
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == ' ' || c == '-' || c == '_';
    if (ok && !(c == ' ' && n == 0)) out[n++] = c;
  }
  while (n > 0 && out[n - 1] == ' ') --n;  // FAT drops trailing spaces
  out[n] = '\0';
  return n;
}

void SeqMode::encodeProject(std::vector<uint8_t>& out) {
  // Encoding is quick; the write afterwards happens without the lock, so the sequencer
  // never waits on flash or the SD card.
  Lock lock(*this);
  out.resize(static_cast<size_t>(seq::encodeProject(project_, nullptr, 0)));
  seq::encodeProject(project_, out.data(), static_cast<int>(out.size()));
}

bool SeqMode::loadBytes(const std::vector<uint8_t>& bytes) {
  const int size = static_cast<int>(bytes.size());
  if (!seq::decodeProject(bytes.data(), size, nullptr)) return false;
  {
    Lock lock(*this);
    sequencer_.stop();
    recorder_.reset();
    seq::decodeProject(bytes.data(), size, &project_);
    sequencer_.queuePattern(0);
  }
  applyProject();
  dirty_ = true;  // the working copy becomes this project
  return true;
}

bool SeqMode::saveSlot(int slot) {
  std::vector<uint8_t> bytes;
  encodeProject(bytes);
  return backend_.writeFile(slot, bytes.data(), static_cast<int>(bytes.size()));
}

bool SeqMode::loadSlot(int slot) {
  const int size = backend_.fileSize(slot);
  if (size <= 0) return false;
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  if (backend_.readFile(slot, bytes.data(), size) != size) return false;
  return loadBytes(bytes);
}

bool SeqMode::saveSd(const char* name) {
  char clean[kSdNameLength + 1];
  if (cleanProjectName(name, clean, sizeof(clean)) == 0) return false;
  std::vector<uint8_t> bytes;
  encodeProject(bytes);
  if (!backend_.writeSdProject(clean, bytes.data(), static_cast<int>(bytes.size()))) return false;
  std::snprintf(sdName_, sizeof(sdName_), "%s", clean);
  return true;
}

bool SeqMode::loadSd(const char* name) {
  const int size = backend_.sdProjectSize(name);
  if (size <= 0 || size > kMaxSdProjectBytes) return false;
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  if (backend_.readSdProject(name, bytes.data(), size) != size) return false;
  if (!loadBytes(bytes)) return false;
  std::snprintf(sdName_, sizeof(sdName_), "%s", name);
  return true;
}

void SeqMode::newProject() {
  {
    Lock lock(*this);
    sequencer_.stop();
    recorder_.reset();
    project_.reset();
    // Track 1 plays the internal synth, so a new project makes sound on headphones.
    project_.tracks[0].profile = kOutputSynth;
    project_.tracks[0].synthPreset = project_.internalPreset;
    sequencer_.queuePattern(0);
  }
  for (uint8_t& note : entryNote_) note = 60;
  applyProject();
  dirty_ = true;
}

}  // namespace ui
