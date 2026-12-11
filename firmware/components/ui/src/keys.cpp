#include "ui/keys.h"

namespace ui {
namespace {

Action arrowFor(char key) {
  switch (key) {
    case ';': return Action::Up;
    case '.': return Action::Down;
    case ',': return Action::Left;
    case '/': return Action::Right;
    default: return Action::None;
  }
}

}  // namespace

char shiftedChar(char c) {
  if (c >= 'a' && c <= 'z') return static_cast<char>(c - 'a' + 'A');
  static constexpr char kPairs[] = "1!2@3#4$5%6^7&8*9(0)-_=+[{]}\\|;:'\",<.>/?";
  for (int i = 0; kPairs[i] && kPairs[i + 1]; i += 2) {
    if (kPairs[i] == c) return kPairs[i + 1];
  }
  return c;
}

KeyAction mapKey(const RawKey& key, bool playView) {
  KeyAction out;
  out.pressed = key.pressed;
  out.fn = key.fn;
  out.shift = key.shift;
  out.ch = key.key;

  // Modifiers on their own do nothing.
  if (key.key >= kKeyFn && key.key <= kKeyAlt) return out;

  if (!key.pressed) {
    const bool printable = key.key >= 0x20 && key.key <= 0x7E;
    if (printable) out.action = Action::Char;
    return out;
  }

  if (key.fn) {
    if (key.key == 'x') {
      out.action = Action::Panic;
      return out;
    }
    if (key.key == '`') {
      out.action = Action::ModeMenu;
      return out;
    }
    if (key.key == 'b') {
      out.action = Action::Flasher;
      return out;
    }
    if (key.key == 'h') {
      out.action = Action::Manual;
      return out;
    }
    if (key.key >= '1' && key.key <= '9') {
      out.action = Action::Page;
      out.page = key.key - '1';
      return out;
    }
  }

  const Action arrow = arrowFor(key.key);
  if (arrow != Action::None && (key.fn || !playView)) {
    out.action = arrow;
    return out;
  }

  switch (key.key) {
    case '-':
      out.action = Action::Dec;
      out.big = key.fn || key.shift;
      return out;
    case '=':
      out.action = Action::Inc;
      out.big = key.fn || key.shift;
      return out;
    case kKeyEnter:
      out.action = Action::Enter;
      return out;
    case kKeyDelete:
    case '`':
      out.action = Action::Back;
      return out;
    case kKeyTab:
      out.action = key.shift ? Action::PrevPage : Action::NextPage;
      return out;
    default:
      break;
  }

  if (key.key >= 0x20 && key.key <= 0x7E) out.action = Action::Char;
  return out;
}

}  // namespace ui
