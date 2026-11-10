#include "ui/settings.h"

namespace ui {
namespace {

constexpr uint8_t kMagic0 = 'B';
constexpr uint8_t kMagic1 = 'M';
constexpr uint8_t kVersion = 1;

}  // namespace

const char* modeName(Mode mode) {
  switch (mode) {
    case Mode::GuitarSynth: return "Guitar Synth";
    case Mode::Sequencer: return "Sequencer";
    case Mode::Lfo: return "LFO";
    default: return "?";
  }
}

const char* modeShortName(Mode mode) {
  switch (mode) {
    case Mode::GuitarSynth: return "SYNTH";
    case Mode::Sequencer: return "SEQ";
    case Mode::Lfo: return "LFO";
    default: return "?";
  }
}

const char* modeDescription(Mode mode) {
  switch (mode) {
    case Mode::GuitarSynth: return "Six voices from the guitar";
    case Mode::Sequencer: return "8 tracks, arps and MIDI FX";
    case Mode::Lfo: return "LFOs and envelopes on CCs";
    default: return "";
  }
}

int encodeSettings(const Settings& settings, uint8_t* out, int size) {
  if (size < kSettingsBlobSize) return 0;
  out[0] = kMagic0;
  out[1] = kMagic1;
  out[2] = kVersion;
  out[3] = static_cast<uint8_t>(settings.mode);
  out[4] = static_cast<uint8_t>(settings.usbRole);
  out[5] = settings.volume;
  out[6] = settings.brightness;
  // Stored as "muted", so blobs from before this setting existed, with a 0 here, play it.
  out[7] = settings.startupSound ? 0 : 1;
  out[8] = settings.waitForKey ? 1 : 0;
  out[9] = settings.bluetooth ? 1 : 0;
  return kSettingsBlobSize;
}

bool decodeSettings(const uint8_t* data, int size, Settings& out) {
  out = Settings{};
  if (size < 3 || data[0] != kMagic0 || data[1] != kMagic1) return false;
  // Newer versions only append fields, so read whatever is there.
  if (size > 3 && data[3] < static_cast<uint8_t>(Mode::kCount)) {
    out.mode = static_cast<Mode>(data[3]);
  }
  if (size > 4 && data[4] <= static_cast<uint8_t>(UsbRole::Host)) {
    out.usbRole = static_cast<UsbRole>(data[4]);
  }
  if (size > 5) out.volume = data[5];
  if (size > 6 && data[6] >= kMinBrightness && data[6] <= 100) out.brightness = data[6];
  if (size > 7) out.startupSound = data[7] == 0;
  if (size > 8) out.waitForKey = data[8] != 0;
  if (size > 9) out.bluetooth = data[9] != 0;
  return true;
}

}  // namespace ui
