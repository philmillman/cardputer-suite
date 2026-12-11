#pragma once
#include <cstdint>

namespace ui {

// Values for RawKey::key that aren't printable. They match platform::Key.
constexpr char kKeyFn = 1;
constexpr char kKeyShift = 2;
constexpr char kKeyCtrl = 3;
constexpr char kKeyOpt = 4;
constexpr char kKeyAlt = 5;
constexpr char kKeyTab = '\t';
constexpr char kKeyEnter = '\n';
constexpr char kKeyDelete = '\b';

// One key going down or up, as the keyboard driver reports it.
struct RawKey {
  char key = 0;  // unshifted character or one of the values above
  bool pressed = true;
  bool fn = false;
  bool shift = false;
};

enum class Action : uint8_t {
  None,
  Up,
  Down,
  Left,
  Right,
  Enter,
  Back,
  Inc,
  Dec,
  NextPage,
  PrevPage,
  Page,      // `page` says which, from 0
  Char,      // any other key; `ch` says which
  Panic,
  ModeMenu,
  Flasher,
  Manual,    // a QR code that opens the firmware's manual
};

struct KeyAction {
  Action action = Action::None;
  bool pressed = true;
  char ch = 0;
  int page = 0;
  bool big = false;  // Shift or Fn held on Inc or Dec: a bigger step
  bool fn = false;
  bool shift = false;
};

// Turns a key into what it means in the UI. Only Char reports key releases, which play
// views need for note-offs; every other release is None.
//
// On a play view the plain keys are all notes, so the arrows need Fn there.
KeyAction mapKey(const RawKey& key, bool playView);

// What Shift gives on a US keyboard, which is what the Cardputer's keycaps show: capitals,
// and the symbols over the digits and punctuation. Anything else comes back as it is.
char shiftedChar(char c);

}  // namespace ui
