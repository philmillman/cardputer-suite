#pragma once
#include <cstdint>

#include "ui/canvas.h"
#include "ui/keys.h"

namespace ui {

class App;

// One page or pushed screen. Screens are owned elsewhere and live for the whole run, so
// the UI never allocates.
class Screen {
 public:
  virtual ~Screen() = default;

  virtual const char* title() const = 0;
  // Returns false if the key wasn't used. An unused Back pops a pushed screen.
  virtual bool onKey(const KeyAction& key, App& app) {
    (void)key;
    (void)app;
    return false;
  }
  virtual void tick(uint32_t nowMs, App& app) {
    (void)nowMs;
    (void)app;
  }
  // `body` is the area under the header.
  virtual void draw(Canvas& canvas, const Rect& body, App& app) = 0;

  // Plain keys play notes here, so the arrows need Fn.
  virtual bool playView() const { return false; }
  // Drawn on top of the screen below it, like a dialog. It gets every key but Panic.
  virtual bool overlay() const { return false; }
  // Called when a confirm dialog this screen opened gets a yes.
  virtual void onConfirm(int id, App& app) {
    (void)id;
    (void)app;
  }
};

}  // namespace ui
