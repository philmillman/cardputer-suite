#pragma once
#include <cstdint>

namespace ui {

enum class Mode : uint8_t { GuitarSynth, Sequencer, Lfo, kCount };
enum class UsbRole : uint8_t { Device, Host };

const char* modeName(Mode mode);
const char* modeShortName(Mode mode);
const char* modeDescription(Mode mode);

// The codec's volume register: 0xBF is 0dB, and each step is 0.5dB.
constexpr uint8_t kVolumeUnity = 0xBF;

// Settings kept across power-off.
struct Settings {
  Mode mode = Mode::GuitarSynth;
  UsbRole usbRole = UsbRole::Device;
  uint8_t volume = kVolumeUnity;
  uint8_t brightness = 50;  // percent
  bool startupSound = true;
  bool waitForKey = true;  // the splash stays up until a key is pressed
  // Bluetooth LE MIDI. Off by default: the radio costs battery and about 60KB of RAM.
  bool bluetooth = false;
};

constexpr int kMinBrightness = 5;
constexpr int kSettingsBlobSize = 10;

// Returns the bytes written, or 0 if `size` is too small.
int encodeSettings(const Settings& settings, uint8_t* out, int size);
// Anything missing or out of range gets its default, so a blob from an older or newer
// build still loads. Returns false, leaving defaults, if it isn't a settings blob at all.
bool decodeSettings(const uint8_t* data, int size, Settings& out);

}  // namespace ui
