// The USB port in host mode, for Workshop Cardputer: a pretend Workshop Computer in its
// boot ROM, the strict one from the desktop tests, plugged in and out with F1. Its card
// keeps what's written to it in the board's folder, as computer-card.bin.
#include <cstdio>
#include <memory>
#include <mutex>

#include "esp_log.h"
#include "fake_picoboot.h"
#include "platform/usb_picoboot.h"
#include "sim/sim.h"

namespace {

constexpr uint32_t kCardBytes = 2 * 1024 * 1024;
std::mutex gLock;
std::unique_ptr<faketest::FakeComputer> gComputer;
bool gBegun = false;

std::string cardPath() { return sim::config().flashDir + "/computer-card.bin"; }

void loadCard(faketest::FakeComputer& c) {
  FILE* f = std::fopen(cardPath().c_str(), "rb");
  if (!f) return;
  std::fread(c.flash.data(), 1, c.flash.size(), f);
  std::fclose(f);
}

void saveCard(const faketest::FakeComputer& c) {
  FILE* f = std::fopen(cardPath().c_str(), "wb");
  if (!f) return;
  std::fwrite(c.flash.data(), 1, c.flash.size(), f);
  std::fclose(f);
}

// After a call: a Computer that rebooted into its new firmware has left boot mode, and so
// is gone from the bus until it's plugged in again in boot mode.
void afterCall() {
  if (gComputer && gComputer->rebooted) {
    saveCard(*gComputer);
    gComputer.reset();
    ESP_LOGI("sim", "the Computer restarted into its new firmware");
  }
}

}  // namespace

namespace sim {

void togglePicoboot() {
  std::lock_guard<std::mutex> lock(gLock);
  if (gComputer) {
    saveCard(*gComputer);
    gComputer.reset();
    ESP_LOGI("sim", "unplugged the Computer");
  } else {
    gComputer = std::make_unique<faketest::FakeComputer>(kCardBytes);
    loadCard(*gComputer);
    ESP_LOGI("sim", "plugged in a Computer in its boot ROM");
  }
}

}  // namespace sim

namespace platform {

esp_err_t usbPicobootBegin() {
  gBegun = true;
  return ESP_OK;
}

PicobootStatus usbPicobootStatus() {
  std::lock_guard<std::mutex> lock(gLock);
  PicobootStatus s;
  if (!gBegun || !gComputer) return s;
  s.attached = true;
  s.ready = !gComputer->stalled();
  s.vid = cards::picoboot::kVendorId;
  s.pid = cards::picoboot::kProductIdRp2040;
  return s;
}

bool usbPicobootControl(uint8_t requestType, uint8_t request, uint8_t* data, int length,
                        uint32_t timeoutMs) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gComputer) return false;
  const bool ok = gComputer->control(requestType, request, data, length, timeoutMs);
  afterCall();
  return ok;
}

bool usbPicobootOut(const uint8_t* data, int length, uint32_t timeoutMs) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gComputer) return false;
  const bool ok = gComputer->bulkOut(data, length, timeoutMs);
  afterCall();
  return ok;
}

int usbPicobootIn(uint8_t* out, int capacity, uint32_t timeoutMs) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gComputer) return -1;
  const int n = gComputer->bulkIn(out, capacity, timeoutMs);
  afterCall();
  return n;
}

}  // namespace platform
