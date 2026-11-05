#pragma once
#include "esp_err.h"
#include "midi/event.h"

namespace platform {

// USB MIDI device. Dev builds also expose a serial port for logs. Release builds
// are MIDI only, in case a USB host such as the H4MIDI objects to a composite device.
//
// The handler runs on the TinyUSB task, so hand events off rather than doing work in it.
using MidiHandler = void (*)(const midi::Event& event, void* context);

esp_err_t usbMidiBegin(MidiHandler handler, void* context);
bool usbMidiMounted();
bool usbMidiSend(const midi::Event& event);

}  // namespace platform
