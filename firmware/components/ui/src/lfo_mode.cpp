#include "ui/lfo_mode.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

#include "seq/binary_io.h"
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

// A project on the SD card, and the working copy: this, the version, the input channel, whether the clock is sent,
// each slot's device as a hash of its name, a bit for each blocked slot, and the slots and
// tempo as a seq::Project.
constexpr uint8_t kSdMagic[4] = {'B', 'M', 'L', 'F'};
constexpr uint8_t kSdVersion = 1;

struct Rig {
  uint8_t inputChannel = 0xFF;
  bool sendClock = false;
  uint16_t hashes[kLfoSlots] = {};
  uint16_t blocked = 0;
  const uint8_t* slots = nullptr;  // a checked seq::Project encoding
  int slotsSize = 0;
};

// Checks the whole file. False for anything that isn't one.
bool readRig(const uint8_t* data, int size, Rig& out) {
  seq::Reader r{data, size};
  for (uint8_t b : kSdMagic) {
    if (r.u8() != b) return false;
  }
  if (r.u8() != kSdVersion) return false;
  out.inputChannel = r.u8();
  if (out.inputChannel > 15 && out.inputChannel != 0xFF) return false;
  out.sendClock = r.u8() != 0;
  for (uint16_t& hash : out.hashes) hash = r.u16();
  out.blocked = r.u16();
  if (!r.ok) return false;
  out.slots = data + r.n;
  out.slotsSize = size - r.n;
  return seq::decodeProject(out.slots, out.slotsSize, nullptr);
}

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
  forgetSources();
}

void LfoMode::forgetSources() {
  for (seq::ModSource& s : lastSource_) s = seq::ModSource::Lfo;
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
  const int size = backend_.fileSize(0);
  std::vector<uint8_t> bytes(static_cast<size_t>(std::max(size, 0)));
  const bool read = size > 0 && backend_.readFile(0, bytes.data(), size) == size;
  Rig rig;
  bool valid = read && readRig(bytes.data(), size, rig);
  bool older = false;
  if (read && !valid && seq::decodeProject(bytes.data(), size, nullptr)) {
    // Up to 0.3.0 it was the slots alone. Which were blocked isn't in there, so any whose
    // device is missing may have been.
    rig.slots = bytes.data();
    rig.slotsSize = size;
    rig.blocked = missingSlots_;
    valid = older = true;
  }
  {
    Lock lock(*this);
    sequencer_.stop();
    // The sequencer task is running, and Motion slots send with the transport stopped, so
    // every slot stays blocked until refreshSlots() has read its chart.
    for (bool& b : blocked_) b = true;
    keepBlocked_ = valid ? rig.blocked : 0;
    if (!valid || !seq::decodeProject(rig.slots, rig.slotsSize, &project_)) defaults();
  }
  apply();
  refreshSlots();
  {
    Lock lock(*this);
    sequencer_.resetMods();
  }
  // LFOs only move while the transport runs, so the internal clock starts straight away.
  if (!project_.externalClock) togglePlay();
  dirty_ = older;  // saved again, with the blocked slots
}

void LfoMode::apply() {
  Lock lock(*this);
  sequencer_.setClockSource(project_.externalClock ? seq::ClockSource::External
                                                   : seq::ClockSource::Internal);
}

void LfoMode::setSlot(int slot) { slot_ = std::clamp(slot, 0, kLfoSlots - 1); }

void LfoMode::setProfile(int slot, int profile, bool takeChannel) {
  {
    Lock lock(*this);
    settings_.slotProfile[slot] = static_cast<uint8_t>(profile);
    keepBlocked_ = static_cast<uint16_t>(keepBlocked_ & ~(1u << slot));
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
    if (mod(slot).cc != cc) keepBlocked_ = static_cast<uint16_t>(keepBlocked_ & ~(1u << slot));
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
  } else {
    block = (keepBlocked_ & (1u << slot)) != 0;
  }
  Lock lock(*this);
  blocked_[slot] = block;
}

void LfoMode::refreshSlots() {
  // deviceMap() keeps the last chart, so runs of slots on one device read it once.
  for (int s = 0; s < kLfoSlots; ++s) refreshSlot(s);
}

void LfoMode::toggleSlot(int slot) {
  Lock lock(*this);
  seq::CcMod& m = mod(slot);
  if (m.source == seq::ModSource::Off) {
    m.source = lastSource_[slot];
  } else {
    lastSource_[slot] = m.source;
    m.source = seq::ModSource::Off;
  }
  dirty_ = true;
}

void LfoMode::toggleSolo(int slot) {
  Lock lock(*this);
  seq::CcMod& m = mod(slot);
  m.solo = !m.solo;
  dirty_ = true;
}

bool LfoMode::anySolo() const {
  for (int s = 0; s < kLfoSlots; ++s) {
    if (mod(s).solo) return true;
  }
  return false;
}

void LfoMode::clearSlot(int slot) {
  {
    Lock lock(*this);
    mod(slot) = defaultMod(slot);
    lastSource_[slot] = seq::ModSource::Lfo;
    std::memset(history_[slot], kNoValue, sizeof(history_[slot]));
  }
  setProfile(slot, 0, false);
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
  keepBlocked_ = 0;
  forgetSources();
  sdName_[0] = '\0';  // a new project, so saving it doesn't replace the old one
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
  encodeRig(bytes);
  return backend_.writeFile(0, bytes.data(), static_cast<int>(bytes.size()));
}

void LfoMode::encodeRig(std::vector<uint8_t>& out) {
  Lock lock(*this);
  auto write = [&](seq::Writer& w) {
    for (uint8_t b : kSdMagic) w.u8(b);
    w.u8(kSdVersion);
    w.u8(settings_.inputChannel);
    w.u8(settings_.sendClock ? 1 : 0);
    uint16_t blocked = 0;
    for (int s = 0; s < kLfoSlots; ++s) {
      w.u16(profiles().nameHash(settings_.slotProfile[s]));
      if (blocked_[s]) blocked = static_cast<uint16_t>(blocked | (1u << s));
    }
    w.u16(blocked);
  };
  seq::Writer count{nullptr};
  write(count);
  const int slots = seq::encodeProject(project_, nullptr, 0);
  out.resize(static_cast<size_t>(count.n + slots));
  seq::Writer w{out.data()};
  write(w);
  seq::encodeProject(project_, out.data() + w.n, slots);
}

bool LfoMode::decodeSd(const std::vector<uint8_t>& bytes) {
  Rig rig;
  if (!readRig(bytes.data(), static_cast<int>(bytes.size()), rig)) return false;
  LfoSettings settings;
  settings.inputChannel = rig.inputChannel;
  settings.sendClock = rig.sendClock;
  for (int s = 0; s < kLfoSlots; ++s) {
    settings.slotProfile[s] = static_cast<uint8_t>(profiles().findHash(rig.hashes[s]));
  }

  bool carriesOn = false;
  missingDevices_ = 0;
  {
    Lock lock(*this);
    const bool following = playing() && project_.externalClock;
    // Motion slots send with the transport stopped too, so every slot stays blocked until
    // refreshSlots() has read its chart.
    for (bool& b : blocked_) b = true;
    keepBlocked_ = rig.blocked;
    seq::decodeProject(rig.slots, rig.slotsSize, &project_);
    settings_ = settings;
    // An external clock that's running keeps the new LFOs on its bars.
    carriesOn = following && project_.externalClock;
    if (!carriesOn) sequencer_.stop();
    forgetSources();
    for (int s = 0; s < kLfoSlots; ++s) {
      seq::CcMod& m = mod(s);
      if (m.source == seq::ModSource::Off) continue;
      const int p = settings_.slotProfile[s];
      if (rig.hashes[s] != 0 && p == 0) ++missingDevices_;
      // Without its chart, it's off, and turning it back on sends nothing until it has
      // another CC or device.
      if ((rig.blocked & (1u << s)) && profiles().device(p) < 0) toggleSlot(s);
    }
  }
  apply();
  refreshSlots();
  {
    Lock lock(*this);
    sequencer_.resetMods();
    std::memset(history_, kNoValue, sizeof(history_));
    if (!carriesOn && !project_.externalClock) sequencer_.start();
  }
  settingsDirty_ = true;
  dirty_ = true;  // the working copy becomes this project
  return true;
}

bool LfoMode::saveSd(const char* name) {
  char clean[kSdNameLength + 1];
  if (cleanProjectName(name, clean, sizeof(clean)) == 0) return false;
  std::vector<uint8_t> bytes;
  encodeRig(bytes);
  if (!backend_.writeSdProject(clean, bytes.data(), static_cast<int>(bytes.size()))) return false;
  std::snprintf(sdName_, sizeof(sdName_), "%s", clean);
  return true;
}

bool LfoMode::loadSd(const char* name) {
  const int size = backend_.sdProjectSize(name);
  if (size <= 0 || size > kMaxSdProjectBytes) return false;
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  if (backend_.readSdProject(name, bytes.data(), size) != size) return false;
  if (!decodeSd(bytes)) return false;
  std::snprintf(sdName_, sizeof(sdName_), "%s", name);
  return true;
}

bool LfoMode::openedNote(char* out, int size) const {
  if (missingDevices_ == 0) return false;
  std::snprintf(out, static_cast<size_t>(size),
                missingDevices_ == 1 ? "Opened. %d slot's device not found"
                                     : "Opened. %d slots' devices not found",
                missingDevices_);
  return true;
}

int LfoMode::encodeSettings(uint8_t* out, int size) const {
  if (size < kSettingsBlobSize) return 0;
  out[0] = 'F';
  out[1] = kVersion;
  out[2] = settings_.inputChannel;
  out[3] = settings_.sendClock ? 1 : 0;
  out[4] = 0;  // was the CC rate, now one of the board's settings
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
  uint16_t missing = 0;
  s.inputChannel = (data[2] < 16) ? data[2] : 0xFF;
  s.sendClock = data[3] != 0;
  for (int i = 0; i < kLfoSlots; ++i) {
    if (version == 1) {
      // Indexes: one past the end falls back to 0 in the library, so any is safe to keep.
      s.slotProfile[i] = data[5 + i];
    } else {
      const auto hash = static_cast<uint16_t>(data[5 + 2 * i] | (data[6 + 2 * i] << 8));
      s.slotProfile[i] = static_cast<uint8_t>(profiles().findHash(hash));
      if (hash != 0 && s.slotProfile[i] == 0) missing = static_cast<uint16_t>(missing | (1u << i));
    }
  }
  settings_ = s;
  missingSlots_ = missing;
  return true;
}

}  // namespace ui
