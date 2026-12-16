#include "eightmu.h"

#include <cstdio>

#include "cards/eightmu.h"
#include "esp_timer.h"
#include "midi/event.h"
#include "platform/usb_midi_host.h"

namespace wscards {
namespace {

void onMidi(const midi::Event&, void*) {
  // The 8mu page only needs the config and SysEx replies.
}

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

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
  sendRequest(nowMs);
}

bool EightMu::sendRequest(uint32_t nowMs) {
  uint8_t request[8];
  const int length = cards::eightmu::request(request, sizeof(request));
  if (length <= 0 || !platform::usbMidiHostSendSysex(request, length)) return false;
  lastRequestMs_.store(nowMs, std::memory_order_relaxed);
  requests_.fetch_add(1, std::memory_order_relaxed);
  return true;
}

bool EightMu::reload() {
  if (!platform::usbMidiHostStatus().midi) return false;
  return sendRequest(nowMs());
}

bool EightMu::write(const cards::eightmu::Config& config) {
  if (!platform::usbMidiHostStatus().midi) return false;
  uint8_t message[cards::eightmu::kConfigLength];
  const int length = cards::eightmu::encode(config, message, sizeof(message));
  return length > 0 && platform::usbMidiHostSendSysex(message, length);
}

bool EightMu::selectBank(uint8_t bank) {
  if (!platform::usbMidiHostStatus().midi) return false;
  const midi::Event event{static_cast<uint8_t>(midi::kProgramChange), bank, 0};
  return platform::usbMidiHostSend(event);
}

EightMu::Status EightMu::status() const {
  Status out;
  out.midi = midi_.load(std::memory_order_relaxed);
  out.seen = seen_.load(std::memory_order_relaxed);
  out.requests = requests_.load(std::memory_order_relaxed);
  out.generation = generation_.load(std::memory_order_relaxed);
  if (out.seen) {
    std::lock_guard<std::mutex> lock(configMutex_);
    out.config = config_;
  }
  return out;
}

void EightMu::onSysex(const uint8_t* data, int length, void* context) {
  static_cast<EightMu*>(context)->handleSysex(data, length);
}

void EightMu::handleSysex(const uint8_t* data, int length) {
  cards::eightmu::Config config;
  if (!cards::eightmu::parse(data, length, config)) return;
  {
    std::lock_guard<std::mutex> lock(configMutex_);
    config_ = config;
  }
  generation_.fetch_add(1, std::memory_order_relaxed);
  seen_.store(true, std::memory_order_relaxed);
}

void EightMu::statusText(char* out, int size) const {
  if (!out || size <= 0) return;
  out[0] = '\0';
  const Status s = status();
  if (!s.midi) return;

  if (!s.seen) {
    std::snprintf(out, size, "%s", s.requests > 3 ? "no 8mu reply" : "waiting for config");
    return;
  }

  const cards::eightmu::Config& c = s.config;
  if (cards::eightmu::support(c) == cards::eightmu::Support::NeedsFirmware15) {
    std::snprintf(out, size, "v1 %u.%u.%u needs 1.5+", c.major, c.minor, c.patch);
    return;
  }
  std::snprintf(out, size, "%s %u.%u.%u  bank %u", c.samd21 ? "v1" : "v2", c.major, c.minor,
                c.patch, static_cast<unsigned>(c.bankIndex) + 1);
}

}  // namespace wscards
