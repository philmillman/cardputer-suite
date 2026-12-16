#include "eightmu.h"

#include <cstdio>

#include "cards/eightmu.h"
#include "midi/event.h"
#include "platform/usb_midi_host.h"

namespace wscards {
namespace {

void onMidi(const midi::Event&, void*) {
  // The editor only needs the config and the button/fader traffic it can watch later.
}

}  // namespace

esp_err_t EightMu::begin() {
  platform::usbMidiHostSetSysexHandler(onSysex, this);
  return platform::usbMidiHostBegin(onMidi, nullptr);
}

void EightMu::tick(uint32_t nowMs) {
  const platform::UsbHostStatus host = platform::usbMidiHostStatus();
  if (!host.midi) {
    midi_.store(false, std::memory_order_relaxed);
    seen_.store(false, std::memory_order_relaxed);
    lastRequestMs_.store(0, std::memory_order_relaxed);
    return;
  }

  midi_.store(true, std::memory_order_relaxed);
  if (seen_.load(std::memory_order_relaxed)) return;

  const uint32_t last = lastRequestMs_.load(std::memory_order_relaxed);
  if (last != 0 && nowMs - last < 1000) return;
  lastRequestMs_.store(nowMs, std::memory_order_relaxed);

  uint8_t request[8];
  const int length = cards::eightmu::request(request, sizeof(request));
  if (length > 0 && platform::usbMidiHostSendSysex(request, length)) {
    requests_.fetch_add(1, std::memory_order_relaxed);
  }
}

void EightMu::onSysex(const uint8_t* data, int length, void* context) {
  static_cast<EightMu*>(context)->handleSysex(data, length);
}

void EightMu::handleSysex(const uint8_t* data, int length) {
  cards::eightmu::Config config;
  if (!cards::eightmu::parse(data, length, config)) return;

  samd21_.store(config.samd21, std::memory_order_relaxed);
  major_.store(config.major, std::memory_order_relaxed);
  minor_.store(config.minor, std::memory_order_relaxed);
  patch_.store(config.patch, std::memory_order_relaxed);
  bank_.store(config.bankIndex, std::memory_order_relaxed);
  seen_.store(true, std::memory_order_relaxed);
}

void EightMu::statusText(char* out, int size) const {
  if (!out || size <= 0) return;
  out[0] = '\0';
  if (!midi_.load(std::memory_order_relaxed)) return;

  if (!seen_.load(std::memory_order_relaxed)) {
    const unsigned requests = requests_.load(std::memory_order_relaxed);
    std::snprintf(out, size, requests > 3 ? "no 8mu reply" : "waiting for config");
    return;
  }

  const unsigned major = major_.load(std::memory_order_relaxed);
  const unsigned minor = minor_.load(std::memory_order_relaxed);
  const unsigned patch = patch_.load(std::memory_order_relaxed);
  const bool v1 = samd21_.load(std::memory_order_relaxed);
  if (v1 && (major < 1 || (major == 1 && minor < 5))) {
    std::snprintf(out, size, "v1 %u.%u.%u needs 1.5+", major, minor, patch);
    return;
  }
  std::snprintf(out, size, "%s %u.%u.%u  bank %u", v1 ? "v1" : "v2", major, minor, patch,
                static_cast<unsigned>(bank_.load(std::memory_order_relaxed)) + 1);
}

}  // namespace wscards
