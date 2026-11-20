#pragma once
#include "esp_err.h"
#include "midi/event.h"

namespace platform {

// USB MIDI device. Dev builds also expose a serial port for logs. Release builds
// are MIDI only, in case a USB host such as the H4MIDI objects to a composite device.
//
// The handler runs on the TinyUSB task, so hand events off rather than doing work in it.
using MidiHandler = void (*)(const midi::Event& event, void* context);

// What a computer shows the device and its MIDI and log ports as. Call before
// usbMidiBegin(); the strings must last. Bay Mud's names otherwise.
void usbMidiSetNames(const char* product, const char* midiPort, const char* logPort);
esp_err_t usbMidiBegin(MidiHandler handler, void* context);
bool usbMidiMounted();
bool usbMidiSend(const midi::Event& event);

// Disconnects USB MIDI and gives the USB port back to the chip's own serial port,
// which is what its built-in flasher uses. Call it just before restarting into
// download mode. The choice survives a restart, so without this the flasher
// comes up with nothing connected to it. Also safe to call in host mode.
void usbHandBackToSerialJtag();

}  // namespace platform
