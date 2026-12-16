#pragma once
#include <cstdint>

#include "esp_err.h"
#include "midi/event.h"
#include "platform/usb_midi.h"

namespace platform {

using SysexHandler = void (*)(const uint8_t* data, int length, void* context);

// USB MIDI host on the Cardputer's USB-C port. It's the same port device mode uses, so a
// boot runs one or the other, never both.
//
// The Cardputer can't put 5V on that port, so the device needs power from elsewhere: a
// powered OTG adapter, a powered hub, or the Grove adapter in docs/hardware.md.
//
// Takes the first device with a MIDI streaming interface, directly or through a hub. The
// handler runs on the host's client task, so hand events off rather than doing work in it.
struct UsbHostStatus {
  bool attached = false;  // a device enumerated
  bool midi = false;      // and its MIDI interface was claimed
  uint16_t vid = 0;
  uint16_t pid = 0;
  char product[24] = "";
  uint32_t packetsIn = 0;
  uint32_t packetsOut = 0;
  uint32_t errors = 0;
};

// A complete SysEx message, including its F0 and F7, is handed here from the host's
// client task. It's called for the device's first MIDI interface, the same one events
// come from.
void usbMidiHostSetSysexHandler(SysexHandler handler, void* context);

esp_err_t usbMidiHostBegin(MidiHandler handler, void* context);
UsbHostStatus usbMidiHostStatus();
// Queues the event, so it doesn't block. Returns false if nothing is connected or the
// queue is full.
bool usbMidiHostSend(const midi::Event& event);
// Queues a complete SysEx message (`data` is F0 ... F7). Returns false if it's too big,
// nothing is connected, or the queue is full.
bool usbMidiHostSendSysex(const uint8_t* data, int length);

}  // namespace platform
