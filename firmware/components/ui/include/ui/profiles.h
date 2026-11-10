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
constexpr int kMaxProfiles = 16;  // the two built-ins included
constexpr int kBuiltInProfiles = 2;
constexpr int kProfileNameLength = 18;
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

// The built-in profiles, then any from SD. Track::profile and LFO slots store an index into
// this, so files are loaded in name order to keep the indexes steady.
class ProfileLibrary {
 public:
  ProfileLibrary() { clearLoaded(); }
  // Back to the built-ins: 0 is "MIDI out" and 1 is the internal "Synth".
  void clearLoaded();
  // False when the library is full.
  bool add(const Profile& profile);
  int count() const { return count_; }
  // Out of range gives profile 0, so a project saved with more profiles still works.
  const Profile& at(int index) const;
  const char* ccName(int profile, uint8_t cc) const { return at(profile).nameFor(cc); }
  bool internal(int profile) const { return at(profile).port == ProfilePort::Synth; }

 private:
  Profile profiles_[kMaxProfiles];
  int count_ = 0;
};

// The library the app uses.
ProfileLibrary& profiles();

// e.g. "74 Cutoff" or "CC74".
void formatCc(int profile, uint8_t cc, char* out, int size);

}  // namespace ui
