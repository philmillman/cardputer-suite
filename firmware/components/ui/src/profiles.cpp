#include "ui/profiles.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace ui {
namespace {

// Copies [start, end) trimmed of spaces into `out`, cut to fit.
void copyTrimmed(const char* start, const char* end, char* out, size_t size) {
  while (start < end && std::isspace(static_cast<unsigned char>(*start))) ++start;
  while (end > start && std::isspace(static_cast<unsigned char>(end[-1]))) --end;
  size_t n = static_cast<size_t>(end - start);
  if (n >= size) n = size - 1;
  std::memcpy(out, start, n);
  out[n] = '\0';
}

bool parseNumber(const char* s, int& out) {
  if (!*s) return false;
  int v = 0;
  for (; *s; ++s) {
    if (*s < '0' || *s > '9') return false;
    v = v * 10 + (*s - '0');
    if (v > 1000) return false;
  }
  out = v;
  return true;
}

void lower(char* s) {
  for (; *s; ++s) *s = static_cast<char>(std::tolower(static_cast<unsigned char>(*s)));
}

}  // namespace

const char* Profile::nameFor(uint8_t number) const {
  for (int i = 0; i < ccCount; ++i) {
    if (cc[i] == number) return ccName[i];
  }
  return nullptr;
}

bool parseProfile(const char* text, int length, Profile& out, int* errorLine) {
  out = Profile{};
  if (errorLine) *errorLine = 0;
  const char* end = text + length;
  int lineNumber = 0;
  for (const char* line = text; line < end;) {
    const char* lineEnd = line;
    while (lineEnd < end && *lineEnd != '\n') ++lineEnd;
    ++lineNumber;
    const char* next = lineEnd < end ? lineEnd + 1 : end;

    // Drop a comment, then split at '='.
    const char* hash = line;
    while (hash < lineEnd && *hash != '#') ++hash;
    const char* eq = line;
    while (eq < hash && *eq != '=') ++eq;
    char key[16];
    char value[40];
    copyTrimmed(line, eq, key, sizeof(key));
    copyTrimmed(eq < hash ? eq + 1 : hash, hash, value, sizeof(value));
    line = next;
    if (!key[0] && !value[0]) continue;

    auto fail = [&]() {
      if (errorLine && *errorLine == 0) *errorLine = lineNumber;
    };
    if (eq == hash) {
      fail();
      continue;
    }
    lower(key);
    int number = 0;
    if (std::strcmp(key, "name") == 0) {
      std::snprintf(out.name, sizeof(out.name), "%s", value);
    } else if (std::strcmp(key, "channel") == 0) {
      if (parseNumber(value, number) && number >= 1 && number <= 16) {
        out.channel = static_cast<int8_t>(number - 1);
      } else {
        fail();
      }
    } else if (std::strcmp(key, "port") == 0) {
      lower(value);
      if (std::strcmp(value, "synth") == 0) {
        out.port = ProfilePort::Synth;
      } else if (std::strcmp(value, "midi") == 0 || std::strcmp(value, "usb") == 0 ||
                 std::strcmp(value, "din") == 0) {
        out.port = ProfilePort::Midi;
      } else {
        fail();
      }
    } else if (parseNumber(key, number)) {
      if (number > 127 || !value[0] || out.ccCount == kProfileCcNames) {
        fail();
        continue;
      }
      out.cc[out.ccCount] = static_cast<uint8_t>(number);
      std::snprintf(out.ccName[out.ccCount], sizeof(out.ccName[0]), "%s", value);
      ++out.ccCount;
    }
    // Other keys are ignored, so newer files still load.
  }
  return out.name[0] != '\0';
}

void ProfileLibrary::clearLoaded() {
  count_ = 0;
  tableCount_ = 0;
  rememberNext_ = 0;
  for (Remembered& r : remembered_) r = Remembered{};
  Profile midi;
  std::snprintf(midi.name, sizeof(midi.name), "MIDI out");
  add(midi);
  // What the internal synth answers to, from synth::GuitarInput.
  static const char kSynth[] =
      "name = Synth\nport = synth\n1 = Vibrato\n64 = Sustain\n74 = Brightness\n";
  Profile synth;
  parseProfile(kSynth, static_cast<int>(sizeof(kSynth) - 1), synth);
  add(synth);
}

bool ProfileLibrary::add(const Profile& profile) {
  if (count_ == kMaxProfiles || tableCount_ == kMaxTextProfiles) return false;
  ProfileEntry& e = entries_[count_++];
  e = ProfileEntry{};
  std::snprintf(e.name, sizeof(e.name), "%s", profile.name);
  e.channel = profile.channel;
  e.port = profile.port;
  e.table = static_cast<int8_t>(tableCount_);
  CcTable& t = tables_[tableCount_++];
  t.count = profile.ccCount;
  std::memcpy(t.cc, profile.cc, sizeof(t.cc));
  std::memcpy(t.name, profile.ccName, sizeof(t.name));
  return true;
}

bool ProfileLibrary::addDevice(const char* name, int device) {
  if (count_ == kMaxProfiles || device < 0 || device > 127) return false;
  ProfileEntry& e = entries_[count_++];
  e = ProfileEntry{};
  std::snprintf(e.name, sizeof(e.name), "%s", name);
  e.device = static_cast<int8_t>(device);
  return true;
}

const ProfileEntry& ProfileLibrary::at(int index) const {
  return (index >= 0 && index < count_) ? entries_[index] : entries_[0];
}

const char* ProfileLibrary::ccName(int profile, uint8_t cc) const {
  const ProfileEntry& e = at(profile);
  if (e.table >= 0) {
    const CcTable& t = tables_[e.table];
    for (int i = 0; i < t.count; ++i) {
      if (t.cc[i] == cc) return t.name[i];
    }
    return nullptr;
  }
  for (const Remembered& r : remembered_) {
    if (r.profile == profile && r.cc == cc) return r.name;
  }
  return nullptr;
}

int ProfileLibrary::profileForDevice(int device) const {
  for (int i = 0; i < count_; ++i) {
    if (entries_[i].device == device && device >= 0) return i;
  }
  return -1;
}

void ProfileLibrary::rememberCcName(int profile, uint8_t cc, const char* name) {
  for (Remembered& r : remembered_) {
    if (r.profile == profile && r.cc == cc) {
      std::snprintf(r.name, sizeof(r.name), "%s", name);
      return;
    }
  }
  Remembered& r = remembered_[rememberNext_];
  rememberNext_ = (rememberNext_ + 1) % kRemembered;
  r.profile = static_cast<int8_t>(profile);
  r.cc = cc;
  std::snprintf(r.name, sizeof(r.name), "%s", name);
}

uint16_t ProfileLibrary::nameHash(int profile) const {
  if (profile <= 0 || profile >= count_) return 0;
  // FNV-1a, folded to 16 bits, never 0.
  uint32_t h = 2166136261u;
  for (const char* p = entries_[profile].name; *p; ++p) {
    h ^= static_cast<uint8_t>(*p);
    h *= 16777619u;
  }
  const auto folded = static_cast<uint16_t>((h >> 16) ^ (h & 0xFFFF));
  return folded == 0 ? 1 : folded;
}

int ProfileLibrary::findHash(uint16_t hash) const {
  if (hash == 0) return 0;
  for (int i = 1; i < count_; ++i) {
    if (nameHash(i) == hash) return i;
  }
  return 0;
}

ProfileLibrary& profiles() {
  static ProfileLibrary library;
  return library;
}

void formatCc(int profile, uint8_t cc, char* out, int size) {
  const char* name = profiles().ccName(profile, cc);
  if (name) {
    std::snprintf(out, static_cast<size_t>(size), "%d %s", cc, name);
  } else {
    std::snprintf(out, static_cast<size_t>(size), "CC%d", cc);
  }
}

}  // namespace ui
