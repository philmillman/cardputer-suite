#pragma once
#include <cstdint>

namespace cards {
namespace eightmu {

// The 8mu's configuration protocol, as used by the 16n/8mu editor.
constexpr int kAnalogControls = 16;  // 8 faders and 8 accelerometer axes
constexpr int kButtons = 4;
constexpr int kBankCount = 8;
constexpr uint8_t kDeviceId = 6;
constexpr int kConfigLength = 122;  // F0, 3 manufacturer bytes, opcode, 116 bytes, F7
constexpr int kPayloadLength = 116;

enum class Support : uint8_t {
  Supported,
  NeedsFirmware15,  // a SAMD21 v1 below 1.5.0
};

// One control's USB or TRS channel and CC. A channel of 0 turns the control off.
struct Control {
  uint8_t channel = 0;
  uint8_t cc = 0;
};

// One of the 8mu's four buttons. Mode 0 is a note; paramA is the note or CC, and
// paramB is the velocity or CC value.
struct Button {
  uint8_t channel = 0;
  uint8_t mode = 0;
  uint8_t paramA = 0;
  uint8_t paramB = 0;
};

// The current bank. The 8mu only sends and accepts one bank at a time.
struct Bank {
  Control usb[kAnalogControls];
  Control trs[kAnalogControls];
  Button usbButtons[kButtons];
  Button trsButtons[kButtons];
};

struct Config {
  uint8_t deviceId = kDeviceId;
  uint8_t major = 0;
  uint8_t minor = 0;
  uint8_t patch = 0;
  bool samd21 = false;  // 8mu v1 rather than the RP2040 v2
  bool ledFlash = true;
  bool ledFlashAccel = false;
  bool controllerFlip = false;
  bool midiThru = true;
  uint8_t trsMode = 0;  // 0 is type A, 1 is type B
  uint8_t bankIndex = 0;
  Bank bank;
};

// Parses an 8mu's 0x0F config reply. The response lays a bank out differently from the
// 0x0E update message, so parse() and encode() deliberately use different offsets.
bool parse(const uint8_t* sysex, int length, Config& out);

// Reads an 0x0E update message in the layout encode() writes. The backup file stores
// these, so one file holds the device options and all eight banks.
bool parseUpdate(const uint8_t* sysex, int length, Config& out);

// Writes a complete 0x0E update message. This is the layout the 8mu's updateConfig()
// reads: USB channels, TRS channels, USB CCs, TRS CCs, USB buttons, TRS buttons.
int encode(const Config& config, uint8_t* out, int capacity);

// Writes the 0x1F request for the current config. Returns the number of bytes, or 0.
int request(uint8_t* out, int capacity);
// Writes a Program Change on channel 1, selecting bank 0 to 7. Returns 0 for a bad bank.
int programChange(uint8_t bank, uint8_t* out, int capacity);

Support support(const Config& config);

// Compares the settings, not the version or device. Used for an unsaved-change check.
bool sameSettings(const Config& a, const Config& b);

}  // namespace eightmu
}  // namespace cards
