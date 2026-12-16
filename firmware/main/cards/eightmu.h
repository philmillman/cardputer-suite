#pragma once
#include <atomic>
#include <cstdint>

#include "esp_err.h"

namespace wscards {

// Watches the USB port for an 8mu and asks for its current configuration. This is the
// first half of the 8mu editor: the protocol is in cards/eightmu, and this keeps the
// hardware side on its own task while the screens read the result. It never writes to
// the 8mu yet.
class EightMu {
 public:
  // Starts the USB MIDI host and its SysEx handler. Safe after usbPicobootBegin(): both
  // drivers share the installed USB host and have their own clients.
  esp_err_t begin();

  // Call from the UI loop. Asks again once a second until the 8mu replies.
  void tick(uint32_t nowMs);

  // A short line for the System page, e.g. "v1 1.5.2 bank 1". Empty when no MIDI device
  // is on the port, so the row can stay out of the page.
  void statusText(char* out, int size) const;

 private:
  static void onSysex(const uint8_t* data, int length, void* context);
  void handleSysex(const uint8_t* data, int length);

  std::atomic<bool> midi_{false};
  std::atomic<bool> seen_{false};
  std::atomic<bool> samd21_{false};
  std::atomic<uint8_t> bank_{0};
  std::atomic<uint8_t> major_{0};
  std::atomic<uint8_t> minor_{0};
  std::atomic<uint8_t> patch_{0};
  std::atomic<uint32_t> lastRequestMs_{0};
  std::atomic<uint32_t> requests_{0};
};

}  // namespace wscards
