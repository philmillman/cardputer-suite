#include "clack/key_player.h"

namespace clack {
namespace {

int punchFor(char key) {
  switch (key) {
    case ',': return static_cast<int>(Punch::Stutter);
    case '.': return static_cast<int>(Punch::TapeStop);
    case '/': return static_cast<int>(Punch::Reverse);
    case ';': return static_cast<int>(Punch::HalfSpeed);
    default: return 0;
  }
}

}  // namespace

bool KeyPlayer::key(const KeyEvent& e, Command& out) {
  out = Command{};
  out.micros = e.micros;
  const Focus focus = focus_.load(std::memory_order_relaxed);
  const int pad = padForKey(e.key);
  const int punch = punchFor(e.key);

  if (!e.pressed) {
    if (pad >= 0 && pads_[pad]) {
      pads_[pad] = false;
      out.type = Command::PadOff;
      out.index = static_cast<uint8_t>(pad);
      return true;
    }
    if (punch && punches_[punch]) {
      punches_[punch] = false;
      out.type = Command::PunchOff;
      out.index = static_cast<uint8_t>(punch);
      return true;
    }
    return false;
  }

  if (focus == Focus::None || e.fn) return false;
  if (pad >= 0) {
    pads_[pad] = true;
    out.index = static_cast<uint8_t>(pad);
    if (e.ctrl || e.opt || e.alt) {
      out.type = Command::RollOn;
      out.value = static_cast<uint8_t>(e.ctrl ? Roll::Eighths
                                              : (e.opt ? Roll::Sixteenths : Roll::ThirtySeconds));
    } else {
      out.type = Command::PadOn;
      out.value = e.shift ? kAccentVelocity : kPlainVelocity;
    }
    return true;
  }
  if (e.key == ' ') {
    out.type = Command::PlayStop;
    return true;
  }
  if (e.shift) return false;
  if (e.key >= '1' && e.key < '1' + kLoops) {
    out.type = focus == Focus::Loops ? Command::Tap : Command::Select;
    out.index = static_cast<uint8_t>(e.key - '1');
    return true;
  }
  if (e.key == '0') {
    out.type = Command::TapTempo;
    return true;
  }
  if (focus == Focus::Loops && punch) {
    punches_[punch] = true;
    out.type = Command::PunchOn;
    out.index = static_cast<uint8_t>(punch);
    return true;
  }
  return false;
}

}  // namespace clack
