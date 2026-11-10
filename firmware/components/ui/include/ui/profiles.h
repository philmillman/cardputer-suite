#pragma once
#include <cstdint>

namespace ui {

// A synth profile: a name, which channel the synth listens on, and names for its CCs, so
// screens can say "Cutoff" instead of "CC74". Profiles are small text files on SD, in
// /profiles, like this:
//
//   # Lines starting with # are comments.
//   name = Minilogue XD
//   channel = 3
//   port = midi
//   43 = Cutoff
//   44 = Resonance
//
// `port` is `midi` (USB and DIN, the default) or `synth` (the Cardputer's own synth).
//
// Device charts from /midi/devices are profiles too, added after the text ones, so they
// don't move the indexes of the profiles above them.
constexpr int kMaxProfiles = 48;      // the two built-ins and devices included
constexpr int kMaxTextProfiles = 16;  // the two built-ins included
constexpr int kBuiltInProfiles = 2;
constexpr int kProfileNameLength = 31;
constexpr int kProfileCcNames = 24;
constexpr int kCcNameLength = 12;

enum class ProfilePort : uint8_t { Midi, Synth };

struct Profile {
  char name[kProfileNameLength + 1] = "";
  int8_t channel = -1;  // 0-15, or -1 when the file doesn't say
  ProfilePort port = ProfilePort::Midi;
  uint8_t ccCount = 0;
  uint8_t cc[kProfileCcNames] = {};
  char ccName[kProfileCcNames][kCcNameLength + 1] = {};

  // nullptr when the profile doesn't name it.
  const char* nameFor(uint8_t number) const;
};

// Returns false if the text has no name. A line that can't be read sets `errorLine` (from
// 1) and is skipped, so one typo doesn't lose the rest of the file.
bool parseProfile(const char* text, int length, Profile& out, int* errorLine = nullptr);

// What the library keeps for each profile. Text profiles' CC names live in a separate
// table; a device's are read from its chart when needed and remembered here.
struct ProfileEntry {
  char name[kProfileNameLength + 1] = "";
  int8_t channel = -1;
  ProfilePort port = ProfilePort::Midi;
  int8_t device = -1;  // the DeviceStore index, for a device chart
  int8_t table = -1;   // the CC name table, for a text profile
};

// The built-in profiles, then any from SD. Track::profile and LFO slots store an index into
// this, so files are loaded in name order to keep the indexes steady.
class ProfileLibrary {
 public:
  ProfileLibrary() { clearLoaded(); }
  // Back to the built-ins: 0 is "MIDI out" and 1 is the internal "Synth".
  void clearLoaded();
  // False when the library is full.
  bool add(const Profile& profile);
  // A device chart, by its DeviceStore index. False when the library is full.
  bool addDevice(const char* name, int device);
  int count() const { return count_; }
  // Out of range gives profile 0, so a project saved with more profiles still works.
  const ProfileEntry& at(int index) const;
  // nullptr when the profile doesn't name it (or hasn't been told the name yet).
  const char* ccName(int profile, uint8_t cc) const;
  bool internal(int profile) const { return at(profile).port == ProfilePort::Synth; }
  // The device index behind a profile, or -1.
  int device(int profile) const { return at(profile).device; }
  // The profile showing a device, or -1.
  int profileForDevice(int device) const;
  // Remembers a CC name from a device's chart, for ccName(). Keeps the most recent few.
  void rememberCcName(int profile, uint8_t cc, const char* name);
  // A 16-bit hash of a profile's name, so a saved slot can find it again after files are
  // added or removed. Profile 0 hashes to 0.
  uint16_t nameHash(int profile) const;
  // The profile with that hash, or 0.
  int findHash(uint16_t hash) const;

 private:
  struct CcTable {
    uint8_t count = 0;
    uint8_t cc[kProfileCcNames] = {};
    char name[kProfileCcNames][kCcNameLength + 1] = {};
  };
  struct Remembered {
    int8_t profile = -1;
    uint8_t cc = 0;
    char name[20] = "";
  };
  static constexpr int kRemembered = 16;
  ProfileEntry entries_[kMaxProfiles];
  CcTable tables_[kMaxTextProfiles];
  Remembered remembered_[kRemembered];
  int count_ = 0;
  int tableCount_ = 0;
  int rememberNext_ = 0;
};

// The library the app uses.
ProfileLibrary& profiles();

// e.g. "74 Cutoff" or "CC74".
void formatCc(int profile, uint8_t cc, char* out, int size);

}  // namespace ui
