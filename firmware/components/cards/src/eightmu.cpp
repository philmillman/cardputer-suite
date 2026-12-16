#include "cards/eightmu.h"

#include <cstring>

namespace cards {
namespace eightmu {
namespace {

constexpr uint8_t kSysexStart = 0xF0;
constexpr uint8_t kSysexEnd = 0xF7;
constexpr uint8_t kManufacturer[] = {0x7D, 0x00, 0x00};
constexpr uint8_t kConfigReply = 0x0F;
constexpr uint8_t kUpdateConfig = 0x0E;
constexpr uint8_t kRequestConfig = 0x1F;
constexpr uint8_t kProgramChangeStatus = 0xC0;

// The reply from 8mu's bankToBytes(): USB channels, USB CCs, TRS channels, TRS CCs.
constexpr int kReplyUsbChannel = 0;
constexpr int kReplyUsbCc = 16;
constexpr int kReplyTrsChannel = 32;
constexpr int kReplyTrsCc = 48;
constexpr int kReplyUsbButton = 64;
constexpr int kReplyTrsButton = 80;

// The update message from 8mu's updateConfig(): USB channels, TRS channels, USB CCs,
// TRS CCs. The two layouts really are different.
constexpr int kUpdateUsbChannel = 0;
constexpr int kUpdateTrsChannel = 16;
constexpr int kUpdateUsbCc = 32;
constexpr int kUpdateTrsCc = 48;
constexpr int kUpdateUsbButton = 64;
constexpr int kUpdateTrsButton = 80;

constexpr int kDeviceStart = 9;
constexpr int kBankStart = 25;

bool sameControl(const Control& a, const Control& b) {
  return a.channel == b.channel && a.cc == b.cc;
}

bool sameButton(const Button& a, const Button& b) {
  return a.channel == b.channel && a.mode == b.mode && a.paramA == b.paramA &&
         a.paramB == b.paramB;
}

}  // namespace

bool parse(const uint8_t* sysex, int length, Config& out) {
  if (!sysex || length != kConfigLength) return false;
  if (sysex[0] != kSysexStart || sysex[1] != kManufacturer[0] ||
      sysex[2] != kManufacturer[1] || sysex[3] != kManufacturer[2] ||
      sysex[4] != kConfigReply || sysex[5] != kDeviceId || sysex[length - 1] != kSysexEnd) {
    return false;
  }

  Config config;
  config.deviceId = sysex[5];
  config.major = sysex[6];
  config.minor = sysex[7];
  config.patch = sysex[8];
  config.samd21 = sysex[18] == 'S' && sysex[19] == 'A' && sysex[20] == 'M' &&
                  sysex[21] == 'D';
  config.ledFlash = sysex[kDeviceStart + 0] != 0;
  config.ledFlashAccel = sysex[kDeviceStart + 1] != 0;
  config.controllerFlip = sysex[kDeviceStart + 2] != 0;
  config.midiThru = sysex[kDeviceStart + 7] != 0;
  config.trsMode = sysex[kDeviceStart + 8];
  config.bankIndex = sysex[kDeviceStart + 15];

  const uint8_t* bank = sysex + kBankStart;
  for (int i = 0; i < kAnalogControls; ++i) {
    config.bank.usb[i].channel = bank[kReplyUsbChannel + i];
    config.bank.usb[i].cc = bank[kReplyUsbCc + i];
    config.bank.trs[i].channel = bank[kReplyTrsChannel + i];
    config.bank.trs[i].cc = bank[kReplyTrsCc + i];
  }
  for (int i = 0; i < kButtons; ++i) {
    const uint8_t* usb = bank + kReplyUsbButton + i * 4;
    const uint8_t* trs = bank + kReplyTrsButton + i * 4;
    config.bank.usbButtons[i] = {usb[0], usb[1], usb[2], usb[3]};
    config.bank.trsButtons[i] = {trs[0], trs[1], trs[2], trs[3]};
  }

  out = config;
  return true;
}

bool parseUpdate(const uint8_t* sysex, int length, Config& out) {
  if (!sysex || length != kConfigLength) return false;
  if (sysex[0] != kSysexStart || sysex[1] != kManufacturer[0] ||
      sysex[2] != kManufacturer[1] || sysex[3] != kManufacturer[2] ||
      sysex[4] != kUpdateConfig || sysex[5] != kDeviceId || sysex[length - 1] != kSysexEnd) {
    return false;
  }

  Config config;
  config.deviceId = sysex[5];
  config.major = sysex[6];
  config.minor = sysex[7];
  config.patch = sysex[8];
  config.ledFlash = sysex[kDeviceStart + 0] != 0;
  config.ledFlashAccel = sysex[kDeviceStart + 1] != 0;
  config.controllerFlip = sysex[kDeviceStart + 2] != 0;
  config.midiThru = sysex[kDeviceStart + 7] != 0;
  config.trsMode = sysex[kDeviceStart + 8];
  config.bankIndex = sysex[kDeviceStart + 15];

  const uint8_t* bank = sysex + kBankStart;
  for (int i = 0; i < kAnalogControls; ++i) {
    config.bank.usb[i].channel = bank[kUpdateUsbChannel + i];
    config.bank.trs[i].channel = bank[kUpdateTrsChannel + i];
    config.bank.usb[i].cc = bank[kUpdateUsbCc + i];
    config.bank.trs[i].cc = bank[kUpdateTrsCc + i];
  }
  for (int i = 0; i < kButtons; ++i) {
    const uint8_t* usb = bank + kUpdateUsbButton + i * 4;
    const uint8_t* trs = bank + kUpdateTrsButton + i * 4;
    config.bank.usbButtons[i] = {usb[0], usb[1], usb[2], usb[3]};
    config.bank.trsButtons[i] = {trs[0], trs[1], trs[2], trs[3]};
  }

  out = config;
  return true;
}

int encode(const Config& config, uint8_t* out, int capacity) {
  if (!out || capacity < kConfigLength) return 0;
  std::memset(out, 0, kConfigLength);

  out[0] = kSysexStart;
  out[1] = kManufacturer[0];
  out[2] = kManufacturer[1];
  out[3] = kManufacturer[2];
  out[4] = kUpdateConfig;
  out[5] = kDeviceId;
  out[6] = config.major;
  out[7] = config.minor;
  out[8] = config.patch;
  out[kDeviceStart + 0] = config.ledFlash ? 1 : 0;
  out[kDeviceStart + 1] = config.ledFlashAccel ? 1 : 0;
  out[kDeviceStart + 2] = config.controllerFlip ? 1 : 0;
  out[kDeviceStart + 7] = config.midiThru ? 1 : 0;
  out[kDeviceStart + 8] = config.trsMode;
  out[kDeviceStart + 15] = config.bankIndex;

  uint8_t* bank = out + kBankStart;
  for (int i = 0; i < kAnalogControls; ++i) {
    bank[kUpdateUsbChannel + i] = config.bank.usb[i].channel;
    bank[kUpdateTrsChannel + i] = config.bank.trs[i].channel;
    bank[kUpdateUsbCc + i] = config.bank.usb[i].cc;
    bank[kUpdateTrsCc + i] = config.bank.trs[i].cc;
  }
  for (int i = 0; i < kButtons; ++i) {
    uint8_t* usb = bank + kUpdateUsbButton + i * 4;
    uint8_t* trs = bank + kUpdateTrsButton + i * 4;
    usb[0] = config.bank.usbButtons[i].channel;
    usb[1] = config.bank.usbButtons[i].mode;
    usb[2] = config.bank.usbButtons[i].paramA;
    usb[3] = config.bank.usbButtons[i].paramB;
    trs[0] = config.bank.trsButtons[i].channel;
    trs[1] = config.bank.trsButtons[i].mode;
    trs[2] = config.bank.trsButtons[i].paramA;
    trs[3] = config.bank.trsButtons[i].paramB;
  }
  out[kConfigLength - 1] = kSysexEnd;
  return kConfigLength;
}

int request(uint8_t* out, int capacity) {
  constexpr uint8_t kRequest[] = {kSysexStart, kManufacturer[0], kManufacturer[1],
                                  kManufacturer[2], kRequestConfig, kSysexEnd};
  if (!out || capacity < static_cast<int>(sizeof(kRequest))) return 0;
  std::memcpy(out, kRequest, sizeof(kRequest));
  return sizeof(kRequest);
}

int programChange(uint8_t bank, uint8_t* out, int capacity) {
  if (!out || capacity < 2 || bank >= kBankCount) return 0;
  out[0] = kProgramChangeStatus;
  out[1] = bank;
  return 2;
}

Support support(const Config& config) {
  if (!config.samd21) return Support::Supported;
  if (config.major > 1) return Support::Supported;
  if (config.major == 1 && config.minor >= 5) return Support::Supported;
  return Support::NeedsFirmware15;
}

bool sameSettings(const Config& a, const Config& b) {
  if (a.ledFlash != b.ledFlash || a.ledFlashAccel != b.ledFlashAccel ||
      a.controllerFlip != b.controllerFlip || a.midiThru != b.midiThru ||
      a.trsMode != b.trsMode || a.bankIndex != b.bankIndex) {
    return false;
  }
  for (int i = 0; i < kAnalogControls; ++i) {
    if (!sameControl(a.bank.usb[i], b.bank.usb[i]) ||
        !sameControl(a.bank.trs[i], b.bank.trs[i])) {
      return false;
    }
  }
  for (int i = 0; i < kButtons; ++i) {
    if (!sameButton(a.bank.usbButtons[i], b.bank.usbButtons[i]) ||
        !sameButton(a.bank.trsButtons[i], b.bank.trsButtons[i])) {
      return false;
    }
  }
  return true;
}

}  // namespace eightmu
}  // namespace cards
