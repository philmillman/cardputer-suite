#pragma once
#include "esp_err.h"
#include "midi/event.h"
#include "platform/usb_midi.h"

namespace platform {

// DIN MIDI through an M5 Unit MIDI on the Grove port, set to +5VOUT. This is the
// backup route if USB routing through the H4MIDI doesn't work out.
esp_err_t dinMidiBegin(MidiHandler handler, void* context);
bool dinMidiSend(const midi::Event& event);

}  // namespace platform
