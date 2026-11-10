#pragma once
#include <cstdint>

#include "esp_err.h"
#include "midi/event.h"
#include "platform/usb_midi.h"

namespace platform {

// MIDI over Bluetooth LE, as a peripheral: the Cardputer advertises as "Cardputer Mud" and
// a Mac, iPad or phone connects to it. One connection at a time.
//
// The handler runs on the NimBLE host task (core 0), so hand events off rather than doing
// work in it. Sends never block: they queue, and a small task packs them into packets every
// few milliseconds. Nothing is queued while no one is listening.
esp_err_t bleMidiBegin(MidiHandler handler, void* context);
bool bleMidiSend(const midi::Event& event);

struct BleMidiStatus {
  bool started = false;
  bool connected = false;
  bool subscribed = false;  // the other end has asked for notifications
  uint16_t mtu = 0;
  uint32_t packetsIn = 0;
  uint32_t packetsOut = 0;
  uint32_t dropped = 0;  // events that didn't fit the queue or the radio's buffers
};
BleMidiStatus bleMidiStatus();

}  // namespace platform
