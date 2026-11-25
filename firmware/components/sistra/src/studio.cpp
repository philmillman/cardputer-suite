#include "sistra/studio.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "sistra/project_io.h"
#include "ui/app.h"

namespace sistra {
namespace {

constexpr uint32_t kSaveDelayMs = 3000;

int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

}  // namespace

void Studio::begin() {
  if (!loadFrom("", true)) {
    // No working copy yet, or it can't be read: an empty project, saved as you go.
    error_[0] = '\0';
  }
}

void Studio::changed() {
  dirty_ = true;
  changedAt_ = now_;
}

void Studio::tick(uint32_t nowMs) {
  now_ = nowMs;
  const JobStatus job = backend_.job();
  // Whoever started a load, once it's done the player is pointed at what's now in the
  // pool, just the once.
  if (job.state == JobState::Done) {
    if (!resolveAfterJob_) {
      resolveAfterJob_ = true;
      if (cropTrack_ >= 0) finishCrop(job);
      resolveSamples();
      if (loadingSlots_) {
        loadingSlots_ = false;
        backend_.clearJob();
      }
    }
  } else {
    resolveAfterJob_ = false;
  }
  if (dirty_ && nowMs - changedAt_ >= kSaveDelayMs) {
    dirty_ = false;
    saveTo("");
  }
}

void Studio::resolveSamples() {
  const Pool& pool = backend_.pool();
  backend_.lock();
  const Project& p = backend_.project();
  for (int i = 0; i < kProjectSamples; ++i) {
    const SampleSlot& slot = p.samples[i];
    SampleRef ref;
    if (slot.used()) ref = sampleRef(pool, pool.findPath(hashText(slot.path), slot.rate));
    backend_.setSample(i, ref);
  }
  backend_.unlock();
}

void Studio::selectTrack(int track) { track_ = clampInt(track, 0, kTracks - 1); }

// ---- Steps ----

const Step* Studio::step(int index) const {
  return project().steps.find(pattern(), track_, index);
}

void Studio::toggleStep(int index) {
  Edit e(*this);
  Project& p = e.project();
  if (p.steps.find(pattern(), track_, index)) {
    p.steps.erase(pattern(), track_, index);
    p.locks.eraseStep(pattern(), track_, index);
  } else if (!p.steps.findOrCreate(pattern(), track_, index)) {
    std::snprintf(error_, sizeof(error_), "Every step is in use");
  }
}

int Studio::fieldValue(const Step& s, Field f) {
  switch (f) {
    case Field::Velocity: return s.velocity;
    case Field::Gate: return s.gate;
    case Field::Probability: return s.probability;
    case Field::Ratchet: return s.ratchet;
    case Field::Nudge: return s.nudge;
    default: return 0;
  }
}

const char* Studio::fieldName(Field f) {
  switch (f) {
    case Field::Velocity: return "Velocity";
    case Field::Gate: return "Length";
    case Field::Probability: return "Chance";
    case Field::Ratchet: return "Ratchet";
    case Field::Nudge: return "Nudge";
    default: return "?";
  }
}

void Studio::changeStep(int index, Field field, int delta) {
  Edit e(*this);
  Project& p = e.project();
  Step* s = p.steps.findOrCreate(pattern(), track_, index);
  if (!s) return;
  const int st = p.tracks[track_].stepTicks;
  switch (field) {
    case Field::Velocity:
      s->velocity = static_cast<uint8_t>(clampInt(s->velocity + delta, 1, 127));
      break;
    case Field::Gate:
      s->gate = static_cast<uint8_t>(clampInt(s->gate + delta, 1, 255));
      break;
    case Field::Probability:
      s->probability = static_cast<uint8_t>(clampInt(s->probability + delta, 0, 100));
      break;
    case Field::Ratchet:
      s->ratchet = static_cast<uint8_t>(clampInt(s->ratchet + (delta > 0 ? 1 : -1), 1, 4));
      break;
    case Field::Nudge:
      s->nudge = static_cast<int8_t>(clampInt(s->nudge + delta, -(st / 2 - 1), st / 2 - 1));
      break;
    default:
      break;
  }
}

void Studio::changeLock(int index, Param param, int delta) {
  Edit e(*this);
  Project& p = e.project();
  if (!p.steps.findOrCreate(pattern(), track_, index)) return;
  int value = p.locks.get(pattern(), track_, index, param);
  if (value < 0) value = lockDefault(p.tracks[track_], param);
  value = clampInt(value + delta, param == Param::Pitch ? 64 - 48 : 0, lockMax(param));
  if (param == Param::Sample) {
    // Only slots that hold something.
    const int dir = delta > 0 ? 1 : -1;
    int v = value;
    for (int i = 0; i < kProjectSamples && !p.samples[v].used(); ++i) {
      v = (v + dir + kProjectSamples) % kProjectSamples;
    }
    if (!p.samples[v].used()) return;
    value = v;
  }
  if (!p.locks.set(pattern(), track_, index, param, static_cast<uint8_t>(value))) {
    std::snprintf(error_, sizeof(error_), "Every lock is in use");
  }
}

void Studio::clearLock(int index, Param param) {
  Edit e(*this);
  e.project().locks.erase(pattern(), track_, index, param);
}

void Studio::clearTrack() {
  Edit e(*this);
  e.project().steps.clearTrack(pattern(), track_);
  e.project().locks.clearTrack(pattern(), track_);
}

void Studio::copyPatternTo(int to) {
  if (to < 0 || to >= kPatterns || to == pattern()) return;
  Edit e(*this);
  Project& p = e.project();
  p.steps.copyPattern(pattern(), to);
  p.locks.copyPattern(pattern(), to);
  for (int t = 0; t < kTracks; ++t) p.lengths[to][t] = p.lengths[pattern()][t];
}

void Studio::setLength(int length) {
  Edit e(*this);
  e.project().lengths[pattern()][track_] = static_cast<uint8_t>(clampInt(length, 1, kMaxSteps));
}

void Studio::setStepTicks(int direction) {
  Edit e(*this);
  Track& t = e.project().tracks[track_];
  int at = 0;
  for (int i = 0; i < kStepTickChoices; ++i) {
    if (kStepTicks[i] == t.stepTicks) at = i;
  }
  t.stepTicks = kStepTicks[clampInt(at + direction, 0, kStepTickChoices - 1)];
}

// ---- Pads and transport ----

void Studio::padOn(int track, uint8_t velocity) {
  PlayerCommand c;
  c.type = PlayerCommand::PadOn;
  c.track = static_cast<uint8_t>(track);
  c.velocity = velocity;
  backend_.send(c);
  if (!recording_ || !player().playing()) return;
  // Onto the nearest step: one hit early lands on the step coming up.
  const Project& p = project();
  const int st = p.tracks[track].stepTicks;
  const int len = p.lengths[pattern()][track];
  const int index = static_cast<int>((player().trackTick(track) + st / 2) / st) % len;
  Edit e(*this);
  Step* s = e.project().steps.findOrCreate(pattern(), track, index);
  if (s) s->velocity = velocity;
}

void Studio::padOff(int track) {
  PlayerCommand c;
  c.type = PlayerCommand::PadOff;
  c.track = static_cast<uint8_t>(track);
  backend_.send(c);
}

void Studio::togglePlay() {
  PlayerCommand c;
  c.type = player().playing() ? PlayerCommand::Stop : PlayerCommand::Play;
  backend_.send(c);
}

void Studio::queuePattern(int pattern) {
  PlayerCommand c;
  c.type = PlayerCommand::QueuePattern;
  c.value = static_cast<uint8_t>(clampInt(pattern, 0, kPatterns - 1));
  backend_.send(c);
}

void Studio::tap() {
  const uint32_t bpm = tap_.tap(backend_.nowMicros(), project().bpmHundredths);
  if (bpm == project().bpmHundredths) return;
  Edit e(*this);
  e.project().bpmHundredths = bpm;
}

void Studio::toggleMute(int track) {
  Edit e(*this);
  e.project().tracks[track].muted = !e.project().tracks[track].muted;
}

void Studio::toggleSolo(int track) {
  Edit e(*this);
  e.project().tracks[track].solo = !e.project().tracks[track].solo;
}

// ---- Samples ----

void Studio::assignSample(const char* path, uint16_t rate, ui::App& app) {
  {
    Edit e(*this);
    Project& p = e.project();
    const int slot = p.slotFor(path, rate);
    if (slot < 0) {
      app.toast("A project holds 32 samples");
      return;
    }
    p.tracks[track_].sound.sample = static_cast<uint8_t>(slot);
  }
  resolveSamples();
  char name[40];
  sampleName(track_, name, sizeof(name));
  char text[40];
  std::snprintf(text, sizeof(text), "Track %d: %s", track_ + 1, name);
  app.toast(text);
}

const char* Studio::targetName() const {
  static char text[12];
  std::snprintf(text, sizeof(text), "Track %d", track_ + 1);
  return text;
}

void Studio::sampleName(int track, char* out, int size) const {
  const uint8_t slot = project().tracks[track].sound.sample;
  if (slot >= kProjectSamples || !project().samples[slot].used()) {
    std::snprintf(out, static_cast<size_t>(size), "-");
    return;
  }
  const char* path = project().samples[slot].path;
  const char* leaf = std::strrchr(path, '/');
  displayName(leaf ? leaf + 1 : path, out, size);
}

SampleRef Studio::sampleOf(int track) const {
  const uint8_t slot = project().tracks[track].sound.sample;
  if (slot >= kProjectSamples) return SampleRef{};
  return player().sample(slot);
}

float Studio::loadProgress() const {
  if (!loadingSlots_) return -1.0f;
  return backend_.job().progress;
}

bool Studio::crop() {
  error_[0] = '\0';
  const Project& p = project();
  const Sound& s = p.tracks[track_].sound;
  if (s.sample >= kProjectSamples || !p.samples[s.sample].used()) {
    std::snprintf(error_, sizeof(error_), "No sample to crop");
    return false;
  }
  const SampleRef sample = sampleOf(track_);
  if (!sample.loaded()) {
    std::snprintf(error_, sizeof(error_), "Not loaded yet");
    return false;
  }
  const uint64_t frames = sample.frames;
  const uint32_t from = static_cast<uint32_t>(frames * s.start / 65536);
  uint32_t to = static_cast<uint32_t>(frames * s.end / 65536);
  if (s.end == 65535) to = sample.frames;
  if (to <= from + 64) {
    std::snprintf(error_, sizeof(error_), "Too short to crop");
    return false;
  }
  uint32_t keep[kProjectSamples];
  int kept = 0;
  for (const SampleSlot& slot : p.samples) {
    if (slot.used()) keep[kept++] = hashText(slot.path);
  }
  const SampleSlot& slot = p.samples[s.sample];
  if (!backend_.startCrop(slot.path, slot.rate, from, to, keep, kept)) {
    std::snprintf(error_, sizeof(error_), backend_.sdReady() ? "Still loading" : "No SD card");
    return false;
  }
  cropTrack_ = track_;
  cropRate_ = slot.rate;
  // Its "done" is new, even if the last job was left done.
  resolveAfterJob_ = false;
  return true;
}

void Studio::finishCrop(const JobStatus& job) {
  const int track = cropTrack_;
  cropTrack_ = -1;
  backend_.clearJob();
  if (job.result != ImportResult::Ok && job.result != ImportResult::AlreadyThere) {
    std::snprintf(notice_, sizeof(notice_), "Can't crop: %s", importResultText(job.result));
    return;
  }
  {
    Edit e(*this);
    Project& p = e.project();
    Sound& s = p.tracks[track].sound;
    const int slot = p.slotFor(job.label, cropRate_);
    if (slot < 0) {
      std::snprintf(notice_, sizeof(notice_), "A project holds 32 samples");
      return;
    }
    s.sample = static_cast<uint8_t>(slot);
    s.start = 0;
    s.end = 65535;
    s.loop = 0;
    // The uncut one goes from the project if nothing else plays it, and from the pool when
    // the space is next needed.
    p.dropUnusedSlots();
  }
  const char* leaf = std::strrchr(job.label, '/');
  char name[28];
  displayName(leaf ? leaf + 1 : job.label, name, sizeof(name));
  std::snprintf(notice_, sizeof(notice_), "Cropped: %s", name);
}

const char* Studio::takeNotice() {
  std::snprintf(noticeOut_, sizeof(noticeOut_), "%s", notice_);
  notice_[0] = '\0';
  return noticeOut_;
}

// ---- Files ----

bool Studio::saveTo(const char* name) {
  backend_.lock();
  const int size = encodeProject(backend_.project(), nullptr, 0);
  std::unique_ptr<uint8_t[]> bytes(new (std::nothrow) uint8_t[size]);
  if (bytes) encodeProject(backend_.project(), bytes.get(), size);
  backend_.unlock();
  if (!bytes) {
    std::snprintf(error_, sizeof(error_), "No memory to save");
    return false;
  }
  if (!backend_.writeProject(name, bytes.get(), size)) {
    std::snprintf(error_, sizeof(error_), backend_.sdReady() ? "Can't write the SD card"
                                                             : "No SD card to save to");
    return false;
  }
  return true;
}

bool Studio::save(const char* name) {
  if (!name || !name[0]) return false;
  {
    Edit e(*this);
    std::snprintf(e.project().name, sizeof(e.project().name), "%s", name);
  }
  std::snprintf(name_, sizeof(name_), "%s", name);
  dirty_ = false;
  return saveTo(name) && saveTo("");
}

bool Studio::loadFrom(const char* name, bool working) {
  const int size = backend_.readProject(name, nullptr, 0);
  if (size <= 0) {
    std::snprintf(error_, sizeof(error_), "Can't read it");
    return false;
  }
  std::unique_ptr<uint8_t[]> bytes(new (std::nothrow) uint8_t[size]);
  if (!bytes || backend_.readProject(name, bytes.get(), size) != size) {
    std::snprintf(error_, sizeof(error_), "Can't read it");
    return false;
  }
  if (!decodeProject(bytes.get(), size, nullptr)) {
    std::snprintf(error_, sizeof(error_), "Not a project this can open");
    return false;
  }
  PlayerCommand stop;
  stop.type = PlayerCommand::Stop;
  if (!working) backend_.send(stop);
  backend_.lock();
  decodeProject(bytes.get(), size, &backend_.project());
  std::snprintf(name_, sizeof(name_), "%s", backend_.project().name);
  backend_.unlock();
  resolveSamples();
  // Whatever's missing from the pool comes in from the card.
  if (backend_.startLoadSlots(backend_.project().samples, kProjectSamples)) {
    loadingSlots_ = true;
    resolveAfterJob_ = false;
  }
  if (!working) saveTo("");
  dirty_ = false;
  return true;
}

bool Studio::load(const char* name) { return loadFrom(name, false); }

void Studio::newProject() {
  PlayerCommand stop;
  stop.type = PlayerCommand::Stop;
  backend_.send(stop);
  {
    Edit e(*this);
    e.project().reset();
  }
  name_[0] = '\0';
  resolveSamples();
}

}  // namespace sistra
