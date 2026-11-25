// The board's USB MIDI port as a pair of CoreMIDI virtual ports, named as the board names
// itself, so a DAW or a MIDI keyboard's software can talk to the simulator.
#include <CoreMIDI/CoreMIDI.h>

#include <atomic>
#include <cstdio>

#include "esp_log.h"
#include "sim/sim.h"

namespace sim {
namespace {

MIDIClientRef gClient = 0;
MIDIEndpointRef gSource = 0;       // what the simulator sends
MIDIEndpointRef gDestination = 0;  // what it receives
std::atomic<MidiByteHandler> gHandler{nullptr};

CFStringRef cfString(const char* text) {
  return CFStringCreateWithCString(kCFAllocatorDefault, text, kCFStringEncodingUTF8);
}

void onPackets(const MIDIPacketList* list, void*, void*) {
  MidiByteHandler handler = gHandler.load();
  if (!handler) return;
  const MIDIPacket* packet = &list->packet[0];
  for (UInt32 i = 0; i < list->numPackets; ++i) {
    handler(packet->data, packet->length);
    packet = MIDIPacketNext(packet);
  }
}

}  // namespace

bool midiBegin(const char* name) {
  if (gClient) return true;
  CFStringRef cfName = cfString(name);
  OSStatus err = MIDIClientCreate(cfName, nullptr, nullptr, &gClient);
  if (err == noErr) err = MIDISourceCreate(gClient, cfName, &gSource);
  if (err == noErr) err = MIDIDestinationCreate(gClient, cfName, onPackets, nullptr, &gDestination);
  CFRelease(cfName);
  if (err != noErr) {
    ESP_LOGE("sim", "CoreMIDI ports failed: %d", static_cast<int>(err));
    return false;
  }
  ESP_LOGI("sim", "MIDI ports \"%s\" are up", name);
  return true;
}

void midiSend(const uint8_t* bytes, int length) {
  if (!gSource) return;
  Byte buffer[64];
  auto* list = reinterpret_cast<MIDIPacketList*>(buffer);
  MIDIPacket* packet = MIDIPacketListInit(list);
  packet = MIDIPacketListAdd(list, sizeof(buffer), packet, 0, static_cast<ByteCount>(length), bytes);
  if (packet) MIDIReceived(gSource, list);
}

void midiOnReceive(MidiByteHandler handler) { gHandler.store(handler); }

}  // namespace sim
