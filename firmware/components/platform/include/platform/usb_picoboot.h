#pragma once
#include <cstdint>

#include "esp_err.h"

namespace platform {

// USB host for a Workshop Computer sitting in its RP2040 boot ROM, on the Cardputer's
// USB-C port. The ROM shows up as 2E8A:0003 with a vendor interface that has one bulk
// endpoint each way, which is all the card writer needs.
//
// It's the same port the MIDI host and device use, so a firmware runs one of them. The
// Cardputer can't put 5V on that port; the Workshop System powers the Computer.
struct PicobootStatus {
  bool attached = false;  // a device enumerated
  bool ready = false;     // it's a boot ROM, its interface is claimed and still working
  uint16_t vid = 0;
  uint16_t pid = 0;
  uint32_t errors = 0;
};

esp_err_t usbPicobootBegin();
PicobootStatus usbPicobootStatus();

// Whole transfers that wait for their answer, for one task at a time and never the UI's.
// Each fails at once when no boot ROM is ready.
//
// A bulk transfer that stalls, fails or times out ends the conversation: `ready` goes
// false and stays false until the Computer is reset or replugged, because the endpoints
// can't be trusted to be in step afterwards. Control requests still work, so the ROM can
// be asked what went wrong.
//
// A control request to the interface with wValue 0. `length` is up to 64.
bool usbPicobootControl(uint8_t requestType, uint8_t request, uint8_t* data, int length,
                        uint32_t timeoutMs);
// Up to 4096 bytes.
bool usbPicobootOut(const uint8_t* data, int length, uint32_t timeoutMs);
// Up to 4096 bytes, `capacity` a multiple of 64. Returns how many arrived, or -1.
int usbPicobootIn(uint8_t* out, int capacity, uint32_t timeoutMs);

}  // namespace platform
