// USB MIDI in a browser. Web MIDI comes with the site page; until then there are no ports,
// as with a board plugged into a charger.
#include "sim/sim.h"

namespace sim {

bool midiBegin(const char*) { return true; }
void midiSend(const uint8_t*, int) {}
void midiOnReceive(MidiByteHandler) {}

}  // namespace sim
