// USB MIDI in a browser, through Web MIDI. A page can't make a port of its own the way
// CoreMIDI can, so the page picks one of the computer's ports to send to and one to hear
// (host/sim/web/sim.js), and these pass the bytes across.
#include <emscripten.h>
#include <emscripten/threading.h>

#include <atomic>

#include "sim/sim.h"

namespace {
std::atomic<sim::MidiByteHandler> gHandler{nullptr};
}  // namespace

namespace sim {

bool midiBegin(const char*) { return true; }

// From any task: Web MIDI lives on the page's main thread, so the bytes are posted there,
// in order.
void midiSend(const uint8_t* bytes, int length) {
  if (length < 1 || length > 3) return;
  MAIN_THREAD_ASYNC_EM_ASM(
      {
        if (Module.simMidiSend) Module.simMidiSend([ $1, $2, $3 ].slice(0, $0));
      },
      length, bytes[0], length > 1 ? bytes[1] : 0, length > 2 ? bytes[2] : 0);
}

void midiOnReceive(MidiByteHandler handler) { gHandler.store(handler); }

}  // namespace sim

extern "C" {
// Called by the page, on its main thread, with a message from the picked input.
EMSCRIPTEN_KEEPALIVE void sim_midi_in(const uint8_t* bytes, int length) {
  if (sim::MidiByteHandler handler = gHandler.load()) handler(bytes, length);
}
}
