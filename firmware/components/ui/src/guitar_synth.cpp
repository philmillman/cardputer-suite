#include "ui/guitar_synth.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#include "ui/seq_mode.h"

namespace ui {
namespace {

constexpr uint8_t kVersion = 1;
constexpr uint8_t kUserVersion = 3;

void copyName(char* out, const char* name) {
  std::snprintf(out, kPresetNameLength + 1, "%s", name ? name : "");
}

bool header(const uint8_t* data, int size, uint8_t magic, int minimum) {
  return size >= minimum && data[0] == magic && data[1] == kVersion;
}

}  // namespace

void noteName(uint8_t note, char* out, int size) {
  static const char* const kNames[12] = {"C", "C#", "D", "D#", "E", "F",
                                         "F#", "G", "G#", "A", "A#", "B"};
  std::snprintf(out, static_cast<size_t>(size), "%s%d", kNames[note % 12], note / 12 - 1);
}

// ---- Sound ----

GuitarSynth::GuitarSynth(SynthBackend& backend) : backend_(backend) {
  sound_.macros = synth::presetMacros(synth::factoryPreset(0));
  sound_.mod = synth::factoryPreset(0).mod;
}

void GuitarSynth::begin() {
  load(true);
  backend_.configureGuitar(guitar_);
}

void GuitarSynth::load(bool fresh) {
  // The preset with the modulation as it's been edited.
  std::unique_ptr<synth::Preset> heard(new (std::nothrow) synth::Preset(basePreset()));
  if (!heard) {
    backend_.loadSound(basePreset(), sound_.macros, fresh);
    return;
  }
  heard->mod = sound_.mod;
  backend_.loadSound(*heard, sound_.macros, fresh);
}

const synth::Preset& GuitarSynth::basePreset() const {
  if (sound_.user) return users_[sound_.slot].preset;
  return synth::factoryPreset(sound_.base);
}

const char* GuitarSynth::soundName() const {
  if (sound_.user) return users_[sound_.slot].name;
  return synth::factoryPreset(sound_.base).name;
}

synth::Macros GuitarSynth::savedMacros() const {
  if (sound_.user) return users_[sound_.slot].macros;
  return synth::presetMacros(basePreset());
}

bool GuitarSynth::edited() const {
  return sound_.macros != savedMacros() || !synth::sameMod(sound_.mod, basePreset().mod);
}

void GuitarSynth::selectFactory(int index) {
  if (index < 0 || index >= synth::kFactoryPresets) return;
  sound_.user = false;
  sound_.slot = 0;
  sound_.base = static_cast<uint8_t>(index);
  sound_.macros = savedMacros();
  sound_.mod = basePreset().mod;
  dirty_ |= kDirtySound;
  load(true);
}

bool GuitarSynth::selectUser(int slot) {
  if (slot < 0 || slot >= kUserPresets || !users_[slot].used) return false;
  sound_.user = true;
  sound_.slot = static_cast<uint8_t>(slot);
  sound_.base = users_[slot].base;
  sound_.macros = users_[slot].macros;
  sound_.mod = users_[slot].preset.mod;
  dirty_ |= kDirtySound;
  load(true);
  return true;
}

void GuitarSynth::step(int direction) {
  // Positions 0..15 are factory presets, then each saved user slot in order.
  int order[synth::kFactoryPresets + kUserPresets];
  int count = 0;
  int current = 0;
  for (int i = 0; i < synth::kFactoryPresets; ++i) {
    if (!sound_.user && sound_.base == i) current = count;
    order[count++] = i;
  }
  for (int i = 0; i < kUserPresets; ++i) {
    if (!users_[i].used) continue;
    if (sound_.user && sound_.slot == i) current = count;
    order[count++] = synth::kFactoryPresets + i;
  }
  const int next = ((current + direction) % count + count) % count;
  if (order[next] < synth::kFactoryPresets) {
    selectFactory(order[next]);
  } else {
    selectUser(order[next] - synth::kFactoryPresets);
  }
}

void GuitarSynth::setMacro(synth::Macro m, int value) {
  const auto clamped = static_cast<uint8_t>(std::clamp(value, 0, 100));
  if (sound_.macros[m] == clamped) return;
  sound_.macros[m] = clamped;
  dirty_ |= kDirtySound;
  load(false);
}

void GuitarSynth::setModParam(synth::Param p, float value) {
  if (synth::paramInfo(p).scope != synth::ParamScope::Mod) return;
  const float before = synth::getParam(sound_.mod, p);
  synth::setParam(sound_.mod, p, value);
  if (synth::getParam(sound_.mod, p) == before) return;
  dirty_ |= kDirtySound;
  load(false);
}

void GuitarSynth::revert() {
  sound_.macros = savedMacros();
  sound_.mod = basePreset().mod;
  dirty_ |= kDirtySound;
  load(false);
}

int GuitarSynth::saveUser(int slot, const char* name) {
  if (slot < 0) {
    for (int i = 0; i < kUserPresets; ++i) {
      if (!users_[i].used) {
        slot = i;
        break;
      }
    }
  }
  if (slot < 0 || slot >= kUserPresets) return -1;
  // The source may be the slot being written, so copy it out first.
  UserPreset saved;
  saved.used = true;
  copyName(saved.name, name && *name ? name : soundName());
  saved.base = sound_.base;
  saved.imported = sound_.user && users_[sound_.slot].imported;
  saved.preset = basePreset();
  saved.preset.name = "";
  saved.preset.mod = sound_.mod;
  saved.macros = sound_.macros;
  users_[slot] = saved;
  sound_.user = true;
  sound_.slot = static_cast<uint8_t>(slot);
  dirty_ |= kDirtyUserPresets | kDirtySound;
  return slot;
}

void GuitarSynth::deleteUser(int slot) {
  if (slot < 0 || slot >= kUserPresets || !users_[slot].used) return;
  const uint8_t base = users_[slot].base;
  const bool imported = users_[slot].imported;
  users_[slot] = UserPreset{};
  dirty_ |= kDirtyUserPresets;
  // The sound keeps playing as an edit of the factory preset it came from, which sounds
  // the same. One from a file has no factory preset, so the base one takes over.
  if (sound_.user && sound_.slot == slot) {
    sound_.user = false;
    sound_.slot = 0;
    sound_.base = base;
    if (imported) {
      sound_.macros = savedMacros();
      sound_.mod = basePreset().mod;
    }
    dirty_ |= kDirtySound;
    if (imported) load(true);
  }
}

int GuitarSynth::userCount() const {
  int n = 0;
  for (const UserPreset& u : users_) n += u.used ? 1 : 0;
  return n;
}

// ---- Presets on the SD card ----

int GuitarSynth::importUser(const char* name, const synth::Preset& preset) {
  int slot = -1;
  for (int i = 0; i < kUserPresets && slot < 0; ++i) {
    if (users_[i].used && std::strcmp(users_[i].name, name) == 0) slot = i;
  }
  for (int i = 0; i < kUserPresets && slot < 0; ++i) {
    if (!users_[i].used) slot = i;
  }
  if (slot < 0) return -1;
  UserPreset& u = users_[slot];
  u = UserPreset{};
  u.used = true;
  u.imported = true;
  copyName(u.name, name);
  u.preset = preset;
  u.preset.name = "";
  u.macros = synth::presetMacros(u.preset);
  dirty_ |= kDirtyUserPresets;
  // Importing over the sound that's playing plays the new one.
  if (sound_.user && sound_.slot == slot) {
    sound_.macros = u.macros;
    sound_.mod = u.preset.mod;
    dirty_ |= kDirtySound;
    load(true);
  }
  return slot;
}

GuitarSynth::SdResult GuitarSynth::importSd(const char* file, int* slot) {
  // Both too big for the UI task's stack.
  std::unique_ptr<char[]> text(new (std::nothrow) char[synth::kPresetTextMax + 1]);
  std::unique_ptr<synth::Preset> preset(new (std::nothrow) synth::Preset);
  if (!text || !preset) return SdResult::NoMemory;
  const int n = backend_.readSdPreset(file, text.get(), synth::kPresetTextMax);
  if (n < 0) return backend_.listSdPresets(nullptr, 0) < 0 ? SdResult::NoCard : SdResult::Unreadable;
  text[n] = '\0';
  char named[64];
  if (!synth::parsePresetText(text.get(), n, *preset, named, sizeof(named))) {
    return SdResult::Unreadable;
  }
  char name[kPresetNameLength + 1];
  if (cleanProjectName(named, name, sizeof(name)) == 0) cleanProjectName(file, name, sizeof(name));
  if (!name[0]) std::snprintf(name, sizeof(name), "Imported");
  const int at = importUser(name, *preset);
  if (slot) *slot = at;
  return at < 0 ? SdResult::Full : SdResult::Ok;
}

GuitarSynth::SdResult GuitarSynth::exportSd(const char* name) {
  std::unique_ptr<char[]> text(new (std::nothrow) char[synth::kPresetTextMax]);
  std::unique_ptr<synth::Preset> heard(new (std::nothrow) synth::Preset);
  if (!text || !heard) return SdResult::NoMemory;
  synth::applyMacros(basePreset(), sound_.macros, *heard);
  heard->mod = sound_.mod;
  const int n = synth::writePresetText(*heard, name, text.get(), synth::kPresetTextMax);
  if (n <= 0) return SdResult::NoMemory;
  if (backend_.writeSdPreset(name, text.get(), n)) return SdResult::Ok;
  return backend_.listSdPresets(nullptr, 0) < 0 ? SdResult::NoCard : SdResult::WriteFailed;
}

// ---- Guitar ----

void GuitarSynth::setGuitar(const synth::GuitarConfig& config) {
  guitar_ = config;
  guitar_.baseChannel &= 15;
  guitar_.bendRangeSemis = std::clamp(guitar_.bendRangeSemis, 1.0f, 48.0f);
  guitar_.holdoffMs = std::min<uint16_t>(guitar_.holdoffMs, 100);
  dirty_ |= kDirtyGuitar;
  backend_.configureGuitar(guitar_);
}

// ---- MIDI ----

void GuitarSynth::onMidi(const midi::Event& e, MidiSource source) {
  if (e.isRealtime()) return;
  log_[logHead_] = {e, source};
  logHead_ = (logHead_ + 1) % kMidiLogSize;
  logCount_ = std::min(logCount_ + 1, kMidiLogSize);
  ++logTotal_;

  if (e.type() == midi::kProgramChange && programChange_) {
    if (e.d1 < synth::kFactoryPresets) {
      selectFactory(e.d1);
    } else {
      selectUser(e.d1 - synth::kFactoryPresets);
    }
  } else if (e.type() == midi::kControlChange) {
    handleCc(e);
  }
}

void GuitarSynth::handleCc(const midi::Event& e) {
  const uint8_t channel = e.channel();
  if (learning_) {
    learning_ = false;
    // One control drives one macro, and one macro listens to one control.
    for (LearnBinding& b : bindings_) {
      if (b.used && (b.macro == learnTarget_ || (b.cc == e.d1 && b.channel == channel))) {
        b = LearnBinding{};
      }
    }
    for (LearnBinding& b : bindings_) {
      if (!b.used) {
        b = {true, channel, e.d1, learnTarget_};
        break;
      }
    }
    dirty_ |= kDirtyLearn;
    return;
  }
  for (const LearnBinding& b : bindings_) {
    if (!b.used || b.cc != e.d1) continue;
    if (b.channel != kAnyChannel && b.channel != channel) continue;
    setMacro(b.macro, (e.d2 * 100 + 63) / 127);
  }
}

void GuitarSynth::setProgramChange(bool on) {
  programChange_ = on;
  dirty_ |= kDirtyLearn;
}

void GuitarSynth::armLearn(synth::Macro m) {
  learning_ = true;
  learnTarget_ = m;
}

const LearnBinding* GuitarSynth::bindingFor(synth::Macro m) const {
  for (const LearnBinding& b : bindings_) {
    if (b.used && b.macro == m) return &b;
  }
  return nullptr;
}

void GuitarSynth::clearBinding(synth::Macro m) {
  for (LearnBinding& b : bindings_) {
    if (b.used && b.macro == m) {
      b = LearnBinding{};
      dirty_ |= kDirtyLearn;
    }
  }
}

const LoggedEvent& GuitarSynth::logEntry(int age) const {
  const int index = ((logHead_ - 1 - age) % kMidiLogSize + kMidiLogSize) % kMidiLogSize;
  return log_[index];
}

uint8_t GuitarSynth::takeDirty() {
  const uint8_t d = dirty_;
  dirty_ = 0;
  return d;
}

// ---- Saving ----

int GuitarSynth::encodeSound(uint8_t* out, int size) const {
  if (size < kSoundBlobSize) return 0;
  out[0] = 'S';
  out[1] = kVersion;
  out[2] = sound_.user ? 1 : 0;
  out[3] = sound_.slot;
  out[4] = sound_.base;
  std::memcpy(out + 5, sound_.macros.value, synth::kMacroCount);
  synth::encodeMod(sound_.mod, out + kSoundBlobSizeV1, size - kSoundBlobSizeV1);
  return kSoundBlobSize;
}

bool GuitarSynth::decodeSound(const uint8_t* data, int size) {
  if (!header(data, size, 'S', kSoundBlobSizeV1)) return false;
  const bool user = data[2] != 0;
  const uint8_t slot = data[3];
  const uint8_t base = data[4];
  if (base >= synth::kFactoryPresets || slot >= kUserPresets) return false;
  // A user slot that's gone since leaves the edit on its factory base.
  sound_.user = user && users_[slot].used;
  sound_.slot = sound_.user ? slot : 0;
  sound_.base = base;
  for (int i = 0; i < synth::kMacroCount; ++i) {
    sound_.macros.value[i] = std::min<uint8_t>(data[5 + i], 100);
  }
  // Saved before modulation, the sound has the preset's.
  if (size <= kSoundBlobSizeV1 ||
      !synth::decodeMod(data + kSoundBlobSizeV1, size - kSoundBlobSizeV1, sound_.mod)) {
    sound_.mod = basePreset().mod;
  }
  return true;
}

int GuitarSynth::encodeUserPresets(uint8_t* out, int size) const {
  if (size < kUserBlobSize) return 0;
  out[0] = 'U';
  out[1] = kUserVersion;
  uint8_t* p = out + 2;
  for (const UserPreset& u : users_) {
    p[0] = (u.used ? 1 : 0) | (u.imported ? 2 : 0);
    std::memcpy(p + 1, u.name, kPresetNameLength);  // the terminator isn't stored
    p[1 + kPresetNameLength] = u.base;
    std::memcpy(p + 2 + kPresetNameLength, u.macros.value, synth::kMacroCount);
    p[2 + kPresetNameLength + synth::kMacroCount] = 0;  // spare
    synth::encodePreset(u.preset, p + kUserRecordV1, synth::kPresetBytes);
    p += kUserRecord;
  }
  return static_cast<int>(p - out);
}

bool GuitarSynth::decodeUserPresets(const uint8_t* data, int size) {
  if (size < 2 || data[0] != 'U') return false;
  const uint8_t version = data[1];
  const int record =
      version == 1 ? kUserRecordV1 : (version == 2 ? kUserRecordV2 : kUserRecord);
  if (version < 1 || version > kUserVersion || size < 2 + kUserPresets * record) return false;
  const uint8_t* p = data + 2;
  for (UserPreset& u : users_) {
    u = UserPreset{};
    u.used = (p[0] & 1) != 0;
    u.imported = (p[0] & 2) != 0;
    std::memcpy(u.name, p + 1, kPresetNameLength);
    u.name[kPresetNameLength] = '\0';
    u.base = p[1 + kPresetNameLength];
    for (int i = 0; i < synth::kMacroCount; ++i) {
      u.macros.value[i] = std::min<uint8_t>(p[2 + kPresetNameLength + i], 100);
    }
    bool ok = u.base < synth::kFactoryPresets;
    if (ok && version == 1) {
      // Then a user preset was only ever a factory one with its macros.
      u.preset = synth::factoryPreset(u.base);
    } else if (ok) {
      ok = synth::decodePreset(p + kUserRecordV1, record - kUserRecordV1, u.preset) > 0;
    }
    u.preset.name = "";
    if (!ok || !u.used) u = UserPreset{};
    p += record;
  }
  return true;
}

int GuitarSynth::encodeGuitar(uint8_t* out, int size) const {
  if (size < kGuitarBlobSize) return 0;
  out[0] = 'G';
  out[1] = kVersion;
  out[2] = static_cast<uint8_t>(guitar_.mode);
  out[3] = guitar_.baseChannel;
  out[4] = guitar_.reverseStrings ? 1 : 0;
  out[5] = static_cast<uint8_t>(guitar_.bendRangeSemis);
  out[6] = guitar_.velocityGate;
  out[7] = static_cast<uint8_t>(guitar_.holdoffMs & 0xFF);
  out[8] = static_cast<uint8_t>(guitar_.holdoffMs >> 8);
  return kGuitarBlobSize;
}

bool GuitarSynth::decodeGuitar(const uint8_t* data, int size) {
  if (!header(data, size, 'G', kGuitarBlobSize)) return false;
  synth::GuitarConfig c;
  if (data[2] <= static_cast<uint8_t>(synth::PickupMode::Poly)) {
    c.mode = static_cast<synth::PickupMode>(data[2]);
  }
  c.baseChannel = data[3] & 15;
  c.reverseStrings = data[4] != 0;
  if (data[5] >= 1 && data[5] <= 48) c.bendRangeSemis = static_cast<float>(data[5]);
  c.velocityGate = std::min<uint8_t>(data[6], 127);
  c.holdoffMs = std::min<uint16_t>(static_cast<uint16_t>(data[7] | (data[8] << 8)), 100);
  guitar_ = c;
  return true;
}

int GuitarSynth::encodeLearn(uint8_t* out, int size) const {
  if (size < kLearnBlobSize) return 0;
  out[0] = 'L';
  out[1] = kVersion;
  out[2] = programChange_ ? 1 : 0;
  uint8_t* p = out + 3;
  for (const LearnBinding& b : bindings_) {
    *p++ = b.used ? 1 : 0;
    *p++ = b.channel;
    *p++ = b.cc;
    *p++ = static_cast<uint8_t>(b.macro);
  }
  return kLearnBlobSize;
}

bool GuitarSynth::decodeLearn(const uint8_t* data, int size) {
  if (!header(data, size, 'L', kLearnBlobSize)) return false;
  programChange_ = data[2] != 0;
  const uint8_t* p = data + 3;
  for (LearnBinding& b : bindings_) {
    b = LearnBinding{};
    const bool valid = p[0] != 0 && p[2] < 128 && p[3] < synth::kMacroCount &&
                       (p[1] < 16 || p[1] == kAnyChannel);
    if (valid) b = {true, p[1], p[2], static_cast<synth::Macro>(p[3])};
    p += 4;
  }
  return true;
}

}  // namespace ui
