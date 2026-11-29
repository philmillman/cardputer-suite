#pragma once
#include <cstdint>

#include "midi/event.h"
#include "synth/guitar_input.h"
#include "synth/macros.h"
#include "synth/patch.h"
#include "synth/preset_io.h"

namespace ui {

constexpr int kUserPresets = 16;
constexpr int kPresetNameLength = 16;
constexpr int kLearnSlots = 16;
constexpr int kMidiLogSize = 64;
constexpr uint8_t kAnyChannel = 0xFF;

// Presets on the SD card, as text (synth/preset_io.h), so they can be made in the web
// preset editor, shared and backed up.
constexpr const char* kSdPresetsFolder = "/sd/baymud/presets";
constexpr const char* kSdPresetExtension = ".txt";
constexpr int kSdPresetNameLength = 24;

// A whole sound: the preset as designed (by saving a factory one, or in the web preset
// editor and imported from SD), and the macros over it as they were saved.
struct UserPreset {
  bool used = false;
  char name[kPresetNameLength + 1] = "";
  uint8_t base = 0;       // the factory preset it was saved from
  bool imported = false;  // came from a file, so `base` means nothing
  synth::Preset preset;   // its name pointer isn't used; `name` is
  synth::Macros macros;
};

// The sound that's loaded: a factory preset or a user slot, with the macros and the
// modulation as they are now.
struct SoundState {
  bool user = false;
  uint8_t slot = 0;  // user slot, when `user`
  uint8_t base = 0;  // factory preset
  synth::Macros macros;
  synth::ModSettings mod;
};

struct LearnBinding {
  bool used = false;
  uint8_t channel = kAnyChannel;
  uint8_t cc = 0;
  synth::Macro macro = synth::Macro::Brightness;
};

// One voice, for the string meters.
struct StringView {
  bool active = false;
  bool gate = false;
  uint8_t note = 0;
  uint8_t level = 0;  // 0..255
  float bend = 0.0f;  // semitones
};

enum class MidiSource : uint8_t { Usb, Din };

struct LoggedEvent {
  midi::Event event;
  MidiSource source = MidiSource::Usb;
};

// What the Guitar Synth screens need from the audio engine. The firmware hands these to
// the audio task; tests and the desktop renderer use a fake.
class SynthBackend {
 public:
  virtual ~SynthBackend() = default;
  // The sound is `preset` with `macros` applied. `fresh` is false when it's the same sound
  // with changed macros, so held notes carry on.
  virtual void loadSound(const synth::Preset& preset, const synth::Macros& macros,
                         bool fresh) = 0;
  virtual void configureGuitar(const synth::GuitarConfig& config) = 0;
  virtual void playNote(uint8_t note, bool on) = 0;
  virtual void readStrings(StringView* out) = 0;  // synth::kVoices entries
  virtual void readMonitor(synth::InputMonitor& out) = 0;
  // The board's motion now, for the Mod page's meters. Not present without an IMU.
  struct Motion {
    bool present = false;
    float tiltX = 0.0f;
    float tiltY = 0.0f;
    float shake = 0.0f;
  };
  virtual Motion motion() { return Motion{}; }
  // Takes the way the board is held now as level.
  virtual void levelMotion() {}

  // Presets on the SD card: kSdPresetsFolder/<name>.txt. Without a card these fail, as
  // they do here for a backend with no SD.
  struct SdPresetName {
    char text[kSdPresetNameLength + 1] = "";
  };
  // The names in name order, up to `max`. -1 when there's no card.
  virtual int listSdPresets(SdPresetName* out, int max) {
    (void)out;
    (void)max;
    return -1;
  }
  virtual int sdPresetSize(const char* name) {
    (void)name;
    return -1;
  }
  virtual int readSdPreset(const char* name, char* out, int capacity) {
    (void)name;
    (void)out;
    (void)capacity;
    return -1;
  }
  virtual bool writeSdPreset(const char* name, const char* text, int size) {
    (void)name;
    (void)text;
    (void)size;
    return false;
  }
};

// Guitar Synth mode's state: presets, macros, guitar setup, MIDI learn and the MIDI log.
// Runs on the UI task. Nothing here touches hardware.
class GuitarSynth {
 public:
  enum Dirty : uint8_t {
    kDirtySound = 1,
    kDirtyUserPresets = 2,
    kDirtyGuitar = 4,
    kDirtyLearn = 8,
  };

  // Starts on the first factory preset, as designed.
  explicit GuitarSynth(SynthBackend& backend);
  SynthBackend& backend() { return backend_; }

  // Sends the loaded sound and guitar setup to the engine. Call after decoding saved state.
  void begin();

  // ---- Sound
  const SoundState& sound() const { return sound_; }
  const char* soundName() const;
  // The preset the macros apply to: the factory one, or the user slot's.
  const synth::Preset& basePreset() const;
  // The macros or the modulation differ from the saved preset.
  bool edited() const;
  void selectFactory(int index);
  // Returns false if the slot is empty.
  bool selectUser(int slot);
  // Moves through the factory presets, then the saved user ones, wrapping round.
  void step(int direction);
  uint8_t macro(synth::Macro m) const { return sound_.macros[m]; }
  void setMacro(synth::Macro m, int value);
  // One of the modulation settings (synth::ParamScope::Mod), clamped into its range.
  float modParam(synth::Param p) const { return synth::getParam(sound_.mod, p); }
  void setModParam(synth::Param p, float value);
  void revert();
  // Saves the current sound. Slot -1 takes the first free one. Returns the slot, or -1
  // if every slot is used.
  int saveUser(int slot, const char* name);
  void deleteUser(int slot);
  const UserPreset& user(int slot) const { return users_[slot]; }
  int userCount() const;

  // ---- Presets on the SD card
  // Keeps `preset` as the user preset called `name`: over the one with that name, else in
  // the first free slot, with its macros where they change nothing. Returns the slot, or
  // -1 if every slot is used.
  int importUser(const char* name, const synth::Preset& preset);
  enum class SdResult : uint8_t { Ok, NoCard, Unreadable, Full, NoMemory, WriteFailed };
  // kSdPresetsFolder/<file>.txt into a user preset, named by its name line or else the
  // file. `slot` gets where it went.
  SdResult importSd(const char* file, int* slot = nullptr);
  // The sound as it's heard, macros and all, to kSdPresetsFolder/<name>.txt.
  SdResult exportSd(const char* name);

  // ---- Guitar
  const synth::GuitarConfig& guitar() const { return guitar_; }
  void setGuitar(const synth::GuitarConfig& config);

  // ---- MIDI
  // Every channel message from USB and DIN, for the log, program change and learn.
  void onMidi(const midi::Event& e, MidiSource source);
  bool programChange() const { return programChange_; }
  void setProgramChange(bool on);
  void armLearn(synth::Macro m);
  void cancelLearn() { learning_ = false; }
  bool learning() const { return learning_; }
  synth::Macro learnTarget() const { return learnTarget_; }
  const LearnBinding* bindingFor(synth::Macro m) const;
  void clearBinding(synth::Macro m);
  int logCount() const { return logCount_; }
  // 0 is the newest.
  const LoggedEvent& logEntry(int age) const;
  uint32_t logTotal() const { return logTotal_; }

  // ---- Saving. Each blob is versioned, and a bad one leaves the defaults.
  uint8_t takeDirty();
  // Then the modulation, which a sound saved before it existed goes without.
  static constexpr int kSoundBlobSizeV1 = 5 + synth::kMacroCount;
  static constexpr int kSoundBlobSize = kSoundBlobSizeV1 + synth::kModBytes;
  // Version 1 held only a factory preset and macros; it still reads.
  static constexpr int kUserRecordV1 = 3 + kPresetNameLength + synth::kMacroCount;
  static constexpr int kUserRecord = 3 + kPresetNameLength + synth::kMacroCount + synth::kPresetBytes;
  // Version 2 held presets from before modulation, a little shorter.
  static constexpr int kUserRecordV2 =
      3 + kPresetNameLength + synth::kMacroCount + synth::kPresetBytesV1;
  static constexpr int kUserBlobSize = 2 + kUserPresets * kUserRecord;
  static constexpr int kGuitarBlobSize = 9;
  static constexpr int kLearnBlobSize = 3 + kLearnSlots * 4;
  int encodeSound(uint8_t* out, int size) const;
  bool decodeSound(const uint8_t* data, int size);
  int encodeUserPresets(uint8_t* out, int size) const;
  bool decodeUserPresets(const uint8_t* data, int size);
  int encodeGuitar(uint8_t* out, int size) const;
  bool decodeGuitar(const uint8_t* data, int size);
  int encodeLearn(uint8_t* out, int size) const;
  bool decodeLearn(const uint8_t* data, int size);

 private:
  synth::Macros savedMacros() const;
  void load(bool fresh);
  void handleCc(const midi::Event& e);

  SynthBackend& backend_;
  SoundState sound_;
  UserPreset users_[kUserPresets];
  synth::GuitarConfig guitar_;
  LearnBinding bindings_[kLearnSlots];
  bool programChange_ = true;
  bool learning_ = false;
  synth::Macro learnTarget_ = synth::Macro::Brightness;
  LoggedEvent log_[kMidiLogSize];
  int logHead_ = 0;
  int logCount_ = 0;
  uint32_t logTotal_ = 0;
  uint8_t dirty_ = 0;
};

// "C4" for 60, "F#2" for 42.
void noteName(uint8_t note, char* out, int size);

}  // namespace ui
