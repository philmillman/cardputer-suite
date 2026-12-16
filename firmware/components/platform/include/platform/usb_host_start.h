#pragma once

#include "esp_err.h"

namespace platform {

// Installs the ESP-IDF USB host and starts its daemon task, once per boot. Each host
// driver still registers its own client, so the card writer and USB MIDI can watch the
// same port. Calling it again returns what the first call did.
esp_err_t usbHostStart();

}  // namespace platform
