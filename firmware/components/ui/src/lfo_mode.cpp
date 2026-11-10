#include "ui/lfo_mode.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

#include "seq/project_io.h"
#include "ui/device_store.h"
#include "ui/profiles.h"

namespace ui {
namespace {

constexpr int kWholeNote = seq::kPpqn * 4;
constexpr int kLfoPeriods[] = {24, 32, 48, 64, 96, 192, 384, 768, 1536, 3072, 6144};
constexpr int kEnvTimes[] = {0, 6, 12, 24, 48, 96, 192, 384, 768, 1536};
constexpr uint8_t kNoValue = 0xFF;
constexpr uint8_t kVersion = 2;  // 1 saved profile indexes, 2 saves name hashes

template <int N>
int stepThrough(const int (&values)[N], int ticks, int direction) {
  int index = 0;
  while (index < N - 1 && values[index] < ticks) ++index;
  if (values[index] == ticks) return values[std::clamp(index + direction, 0, N - 1)];
  // Off the list, the first step lands on the nearest value in that direction.
  if (values[index] < ticks) return values[N - 1];  // past the end
  if (direction > 0) return values[index];
  return values[std::max(index - 1, 0)];
}

seq::CcMod defaultMod(int slot) {
  seq::CcMod m;
  m.source = seq::ModSource::Off;
  m.cc = static_cast<uint8_t>(slot < 8 ? 70 + slot : 14 + slot);  // unassigned-ish CCs
  m.channel = 0;
  m.lfo.periodTicks = kWholeNote;
  return m;
}

}  // namespace

void formatTicks(int ticks, char* out, int size) {
  const auto n = static_cast<size_t>(size);
  if (ticks <= 0) {
    std::snprintf(out, n, "0");
  } else if (ticks % kWholeNote == 0) {
    const int bars = ticks / kWholeNote;
    std::snprintf(out, n, bars == 1 ? "%d bar" : "%d bars", bars);
  } else if (ticks % 3 == 0 && kWholeNote % ticks == 0) {
    std::snprintf(out, n, "1/%d", kWholeNote / ticks);
  } else if ((2 * kWholeNote) % (3 * ticks) == 0) {
    std::snprintf(out, n, "1/%dT", 2 * kWholeNote / (3 * ticks));
  } else {
    std::snprintf(out, n, "%d ticks", ticks);
  }
}

int nextLfoPeriod(int ticks, int direction) { return stepThrough(kLfoPeriods, ticks, direction); }
int nextEnvTime(int ticks, int direction) { return stepThrough(kEnvTimes, ticks, direction); }

LfoMode::LfoMode(seq::Project& project, seq::Sequencer& sequencer, SeqBackend& backend)
    : project_(project), sequencer_(sequencer), backend_(backend) {
  std::memset(history_, kNoValue, sizeof(history_));
}

seq::CcMod& LfoMode::mod(int slot) {
  return project_.tracks[slot / seq::kCcMods].mods[slot % seq::kCcMods];
}

const seq::CcMod& LfoMode::mod(int slot) const {
  return project_.tracks[slot / seq::kCcMods].mods[slot % seq::kCcMods];
}

int LfoMode::value(int slot) const {
  return sequencer_.modValue(static_cast<uint8_t>(slot / seq::kCcMods),
                             static_cast<uint8_t>(slot % seq::kCcMods));
}

void LfoMode::defaults() {
  project_.reset();
  for (int s = 0; s < kLfoSlots; ++s) mod(s) = defaultMod(s);
}

void LfoMode::begin() {
  bool loaded = false;
  const int size = backend_.fileSize(0);
  std::vector<uint8_t> bytes(static_cast<size_t>(std::max(size, 0)));
  const bool valid = size > 0 && backend_.readFile(0, bytes.data(), size) == size &&
                     seq::decodeProject(bytes.data(), size, nullptr);
  {
    Lock lock(*this);
    sequencer_.stop();
    if (valid) loaded = seq::decodeProject(bytes.data(), size, &project_);
    if (!loaded) defaults();
  }
  apply();
  refreshSlots();
  // LFOs only move while the transport runs, so the internal clock starts straight away.
  if (!project_.externalClock) togglePlay();
  dirty_ = false;
}

void LfoMode::apply() {
  Lock lock(*this);
  sequencer_.setClockSource(project_.externalClock ? seq::ClockSource::External
                                                   : seq::ClockSource::Internal);
  sequencer_.setCcPerUpdate(settings_.fastOutput ? 8 : 4);
}

void LfoMode::setSlot(int slot) { slot_ = std::clamp(slot, 0, kLfoSlots - 1); }

void LfoMode::setProfile(int slot, int profile, bool takeChannel) {
  {
    Lock lock(*this);
    settings_.slotProfile[slot] = static_cast<uint8_t>(profile);
    const int channel = profiles().at(profile).channel;
    if (takeChannel && channel >= 0) mod(slot).channel = static_cast<int8_t>(channel);
    settingsDirty_ = true;
    dirty_ = true;
  }
  refreshSlot(slot);
}

void LfoMode::setCc(int slot, uint8_t cc) {
  {
    Lock lock(*this);
    mod(slot).cc = cc;
    dirty_ = true;
  }
  refreshSlot(slot);
}

const DeviceMap* LfoMode::deviceMap(int profile) {
  const int device = profiles().device(profile);
  if (device < 0 || !store_) return nullptr;
  if (device == mapDevice_ && map_) return map_.get();
  if (!map_) map_.reset(new (std::nothrow) DeviceMap);
  if (!map_) return nullptr;
  mapDevice_ = device;
  if (!store_->readDevice(device, *map_)) map_->clear();
  return map_->count() > 0 ? map_.get() : nullptr;
}

const DeviceCc* LfoMode::deviceCc(int slot) {
  const DeviceMap* map = deviceMap(profile(slot));
  return map ? map->find(mod(slot).cc) : nullptr;
}

void LfoMode::refreshSlot(int slot) {
  const int p = profile(slot);
  const DeviceMap* map = deviceMap(p);
  const uint8_t cc = mod(slot).cc;
  bool block = false;
  if (map) {
    block = map->blocks(cc);
    if (const DeviceCc* entry = map->find(cc)) profiles().rememberCcName(p, cc, map->name(*entry));
  } else if (profiles().device(p) >= 0) {
    // A device whose chart can't be read now: nothing is known to be safe, so block it
    // rather than risk an Action.
    block = true;
  }
  Lock lock(*this);
  blocked_[slot] = block;
}

void LfoMode::refreshSlots() {
  // deviceMap() keeps the last chart, so runs of slots on one device read it once.
  for (int s = 0; s < kLfoSlots; ++s) refreshSlot(s);
}

void LfoMode::resetSlots() {
  {
    Lock lock(*this);
    const bool wasPlaying = sequencer_.playing();
    const uint32_t bpm = project_.bpmHundredths;
    const bool external = project_.externalClock;
    sequencer_.stop();
    defaults();
    project_.bpmHundredths = bpm;
    project_.externalClock = external;
    if (wasPlaying) sequencer_.start();
  }
  for (uint8_t& p : settings_.slotProfile) p = 0;
  for (bool& b : blocked_) b = false;
  std::memset(history_, kNoValue, sizeof(history_));
  settingsDirty_ = true;
  dirty_ = true;
}

// ---- Transport ----

void LfoMode::togglePlay() {
  Lock lock(*this);
  if (sequencer_.playing()) {
    sequencer_.stop();
  } else {
    sequencer_.start();
  }
}

void LfoMode::tap() {
  Lock lock(*this);
  sequencer_.tapTempo(backend_.nowMicros());
  dirty_ = true;
}

void LfoMode::setBpm(int hundredths) {
  Lock lock(*this);
  project_.bpmHundredths = static_cast<uint32_t>(std::clamp(hundredths, 2000, 30000));
  dirty_ = true;
}

void LfoMode::setExternalClock(bool external) {
  {
    Lock lock(*this);
    project_.externalClock = external;
  }
  apply();
  // Back on the internal clock, the LFOs start moving again at once.
  if (!external && !playing()) togglePlay();
  dirty_ = true;
}

// ---- Settings ----

void LfoMode::setInputChannel(uint8_t channel) {
  settings_.inputChannel = channel;
  settingsDirty_ = true;
}

void LfoMode::setSendClock(bool on) {
  settings_.sendClock = on;
  settingsDirty_ = true;
}

void LfoMode::setFastOutput(bool on) {
  settings_.fastOutput = on;
  settingsDirty_ = true;
  apply();
}

bool LfoMode::shouldSend(const midi::Event& e) const {
  if (e.type() == midi::kControlChange) {
    for (int s = 0; s < kLfoSlots; ++s) {
      if (!blocked_[s]) continue;
      const seq::CcMod& m = mod(s);
      if (m.cc == e.d1 && (m.channel < 0 ? 0 : m.channel) == e.channel()) return false;
    }
    return true;
  }
  if (!e.isRealtime()) return true;
  // Following an external clock, sending it back would loop.
  return settings_.sendClock && !project_.externalClock;
}

// ---- MIDI in ----

void LfoMode::input(const midi::Event& e) {
  if (e.isRealtime()) {
    sequencer_.handleMidi(e);
    return;
  }
  if (settings_.inputChannel != 0xFF && e.channel() != settings_.inputChannel) return;
  // Every slot's envelope listens; a slot set to LFO ignores the gate unless it retriggers.
  if (e.isNoteOn()) {
    for (uint8_t t = 0; t < kLfoSlots / seq::kCcMods; ++t) sequencer_.gateOn(t);
  } else if (e.isNoteOff()) {
    for (uint8_t t = 0; t < kLfoSlots / seq::kCcMods; ++t) sequencer_.gateOff(t);
  }
}

// ---- Scope ----

void LfoMode::sample() {
  Lock lock(*this);
  for (int s = 0; s < kLfoSlots; ++s) {
    const int v = mod(s).source == seq::ModSource::Off ? -1 : value(s);
    history_[s][historyHead_] = v < 0 ? kNoValue : static_cast<uint8_t>(v);
  }
  historyHead_ = (historyHead_ + 1) % kLfoHistory;
  historyCount_ = std::min(historyCount_ + 1, kLfoHistory);
}

int LfoMode::history(int slot, int age) const {
  if (age < 0 || age >= historyCount_) return -1;
  const int index = ((historyHead_ - 1 - age) % kLfoHistory + kLfoHistory) % kLfoHistory;
  const uint8_t v = history_[slot][index];
  return v == kNoValue ? -1 : v;
}

// ---- Saving ----

bool LfoMode::takeDirty() {
  const bool d = dirty_;
  dirty_ = false;
  return d;
}

bool LfoMode::takeSettingsDirty() {
  const bool d = settingsDirty_;
  settingsDirty_ = false;
  return d;
}

bool LfoMode::saveWorking() {
  std::vector<uint8_t> bytes;
  {
    Lock lock(*this);
    bytes.resize(static_cast<size_t>(seq::encodeProject(project_, nullptr, 0)));
    seq::encodeProject(project_, bytes.data(), static_cast<int>(bytes.size()));
  }
  return backend_.writeFile(0, bytes.data(), static_cast<int>(bytes.size()));
}

int LfoMode::encodeSettings(uint8_t* out, int size) const {
  if (size < kSettingsBlobSize) return 0;
  out[0] = 'F';
  out[1] = kVersion;
  out[2] = settings_.inputChannel;
  out[3] = settings_.sendClock ? 1 : 0;
  out[4] = settings_.fastOutput ? 1 : 0;
  for (int i = 0; i < kLfoSlots; ++i) {
    const uint16_t hash = profiles().nameHash(settings_.slotProfile[i]);
    out[5 + 2 * i] = static_cast<uint8_t>(hash & 0xFF);
    out[6 + 2 * i] = static_cast<uint8_t>(hash >> 8);
  }
  return kSettingsBlobSize;
}

bool LfoMode::decodeSettings(const uint8_t* data, int size) {
  if (size < 5 || data[0] != 'F') return false;
  const int version = data[1];
  if (version == 1 && size < 5 + kLfoSlots) return false;
  if (version == 2 && size < kSettingsBlobSize) return false;
  if (version != 1 && version != 2) return false;
  LfoSettings s;
  s.inputChannel = (data[2] < 16) ? data[2] : 0xFF;
  s.sendClock = data[3] != 0;
  s.fastOutput = data[4] != 0;
  for (int i = 0; i < kLfoSlots; ++i) {
    if (version == 1) {
      // Indexes: one past the end falls back to 0 in the library, so any is safe to keep.
      s.slotProfile[i] = data[5 + i];
    } else {
      const auto hash = static_cast<uint16_t>(data[5 + 2 * i] | (data[6 + 2 * i] << 8));
      s.slotProfile[i] = static_cast<uint8_t>(profiles().findHash(hash));
    }
  }
  settings_ = s;
  return true;
}

}  // namespace ui
