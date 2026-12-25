// The Cardputer simulator in a browser: the page (host/sim/web) draws the screen, sends
// keys and plays the audio, and these are the calls it makes. The firmware runs on its own
// threads, as on the desktop.
#include <emscripten.h>

#include <cstdint>
#include <cstdlib>
#include <string>

#include "sim/sim.h"

#ifndef SIM_FIRMWARE
#error "SIM_FIRMWARE names the firmware: baymud, sistra or clack"
#endif

namespace sim {
// No USB host port to plug a Workshop Computer into, in a browser.
void togglePicoboot() {}
}  // namespace sim

extern "C" {

// Starts the firmware, once the page has its files from IndexedDB. `restarted` is set
// when the firmware restarted itself, as a mode change does.
EMSCRIPTEN_KEEPALIVE void sim_start(int restarted, int mic) {
  sim::Config& c = sim::config();
  c.firmware = SIM_FIRMWARE;
  c.partitionsCsv = "/partitions.csv";
  c.flashDir = std::string("/sim/") + SIM_BOARD;
  c.sdDir = "/sim/sd";
  c.restarted = restarted != 0;
  c.mic = mic != 0;
  sim::startFirmware();
}

// A key going down or up: the Cardputer's character or one of platform::Key.
EMSCRIPTEN_KEEPALIVE void sim_key(int key, int pressed, int arrow) {
  platform::KeyEvent k;
  k.key = static_cast<char>(key);
  k.pressed = pressed != 0;
  sim::pushKey(k, arrow != 0);
}

// The board's tilt in degrees (right edge down and top edge down are +), and a shake.
EMSCRIPTEN_KEEPALIVE void sim_tilt(float rollDegrees, float pitchDegrees) {
  sim::setTilt(rollDegrees, pitchDegrees);
}

EMSCRIPTEN_KEEPALIVE void sim_shake() { sim::shake(); }

EMSCRIPTEN_KEEPALIVE uint32_t sim_frame() { return sim::frameCount(); }

// Copies the screen to `out` (kWidth * kHeight of 0x00RRGGBB) and returns how bright the
// backlight makes it look, 0-1000.
EMSCRIPTEN_KEEPALIVE int sim_copy_frame(uint32_t* out) {
  uint8_t backlight = 255;
  sim::copyPixels(out, backlight);
  return static_cast<int>(sim::perceivedBacklight(backlight) * 1000.0f + 0.5f);
}

EMSCRIPTEN_KEEPALIVE int sim_restart_requested() {
  std::string next;
  return sim::restartRequested(next) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void* sim_alloc(int bytes) { return std::malloc(static_cast<size_t>(bytes)); }

}  // extern "C"

// The page starts the firmware; main only has to leave the runtime up.
int main() { return 0; }
