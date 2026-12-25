#pragma once
#include <atomic>
#include <cstdint>

#include "clack/audio.h"
#include "clack/looper.h"

namespace clack {

// One key going down or up, with what was held with it.
struct KeyEvent {
  char key = 0;  // as ui::RawKey has it
  bool pressed = true;
  bool fn = false;
  bool shift = false;
  bool ctrl = false;
  bool opt = false;
  bool alt = false;
  uint32_t micros = 0;
};

// What the screen that's showing leaves to the player.
enum class Focus : uint8_t {
  None,   // nothing: it's a list, a dialog or somewhere to type
  Pads,   // the pads, with the loop keys only picking a loop
  Loops,  // the pads, the loop keys and the held effects
};

// Takes the keys that play straight from the keyboard to the audio task, without waiting
// for the screen to draw. The rest are the screens'.
//
// The key task owns it, except for setFocus().
class KeyPlayer {
 public:
  void setFocus(Focus focus) { focus_.store(focus, std::memory_order_relaxed); }
  // True if the key was one to play; then `out` is what to send. A key let go is always
  // sent if its press was, whatever is showing by then.
  bool key(const KeyEvent& e, Command& out);

 private:
  std::atomic<Focus> focus_{Focus::None};
  bool pads_[kPads] = {};
  bool punches_[5] = {};
};

}  // namespace clack
