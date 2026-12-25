// The Cardputer's drivers that every front end shares: the screen and keyboard through
// sim/sim.h, a folder for the SD card, USB MIDI through sim::midi*, and the other firmware.
// Audio is each front end's own.
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "esp_log.h"
#include "esp_timer.h"
#include "midi/parser.h"
#include "platform/battery.h"
#include "platform/board.h"
#include "platform/din_midi.h"
#include "platform/display.h"
#include "platform/firmware_slot.h"
#include "platform/i2c_bus.h"
#include "platform/imu.h"
#include "platform/keyboard.h"
#include "platform/matrix_keyboard.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "platform/usb_midi_host.h"
#include "sim/sim.h"
#include "ui/canvas.h"

namespace platform {
namespace {

uint32_t rgbFrom565(uint16_t c) {
  const uint32_t r = (c >> 11) & 0x1F;
  const uint32_t g = (c >> 5) & 0x3F;
  const uint32_t b = c & 0x1F;
  return ((r * 255 / 31) << 16) | ((g * 255 / 63) << 8) | (b * 255 / 31);
}

// What the display last drew, for print() to draw over.
uint32_t gScreen[Display::kWidth * Display::kHeight];

}  // namespace

// ---- Display ----

bool Display::init() {
  fillScreen(TFT_BLACK);
  return true;
}

void Display::fillScreen(uint16_t rgb565) {
  std::fill(std::begin(gScreen), std::end(gScreen), rgbFrom565(rgb565));
  sim::putPixels(gScreen);
}

void Display::setBrightness(uint8_t level) { sim::setBacklight(level); }

void Display::setTextColor(uint16_t fg, uint16_t bg) {
  fg_ = fg;
  bg_ = bg;
}

void Display::setCursor(int x, int y) {
  cursorX_ = x;
  cursorY_ = y;
}

void Display::print(const char* text) {
  // LovyanGFX's default font is 6x8, as the canvas's small one.
  static ui::Canvas scratch;
  scratch.clear(0);
  const int width = scratch.text(cursorX_, cursorY_, text, 1);
  for (int y = cursorY_; y < std::min(cursorY_ + 8, kHeight); ++y) {
    for (int x = cursorX_; x < std::min(cursorX_ + width, kWidth); ++x) {
      if (x < 0 || y < 0) continue;
      gScreen[y * kWidth + x] = rgbFrom565(scratch.at(x, y) ? fg_ : bg_);
    }
  }
  cursorX_ += width;
  sim::putPixels(gScreen);
}

void Display::pushIndexed(const uint8_t* pixels, const uint16_t* palette) {
  for (int i = 0; i < kWidth * kHeight; ++i) {
    const uint16_t be = palette[pixels[i]];
    gScreen[i] = rgbFrom565(static_cast<uint16_t>((be >> 8) | (be << 8)));
  }
  sim::putPixels(gScreen);
}

// ---- Keyboard ----

esp_err_t Keyboard::begin() { return ESP_OK; }

bool Keyboard::poll(KeyEvent& event) { return sim::popKey(event); }

// Workshop Cardputer looks on the I2C bus to tell the ADV from the original Cardputer. This
// is an ADV, so the original's keyboard never starts.
i2c_master_bus_handle_t i2cBus() { return nullptr; }
esp_err_t i2cBusRelease() { return ESP_OK; }

esp_err_t MatrixKeyboard::begin() { return ESP_ERR_NOT_SUPPORTED; }
bool MatrixKeyboard::poll(KeyEvent&) { return false; }

// ---- SD card ----

namespace {
bool gSdMounted = false;
}

esp_err_t sdMount() {
  const std::string& dir = sim::config().sdDir;
  if (dir.empty() || access(dir.c_str(), R_OK | W_OK) != 0) return ESP_ERR_NOT_FOUND;
  gSdMounted = true;
  return ESP_OK;
}

bool sdMounted() { return gSdMounted; }

bool sdSelfTest(char* message, size_t length) {
  if (!gSdMounted) {
    std::snprintf(message, length, "no card");
    return false;
  }
  const std::string path = sim::config().sdDir + "/.sim_test";
  FILE* f = std::fopen(path.c_str(), "wb");
  const char probe[] = "cardputer";
  bool ok = f && std::fwrite(probe, 1, sizeof(probe), f) == sizeof(probe);
  if (f) std::fclose(f);
  char back[sizeof(probe)] = {};
  f = ok ? std::fopen(path.c_str(), "rb") : nullptr;
  ok = f && std::fread(back, 1, sizeof(back), f) == sizeof(back) &&
       std::memcmp(back, probe, sizeof(probe)) == 0;
  if (f) std::fclose(f);
  std::remove(path.c_str());
  struct statvfs vfs;
  const unsigned long long mb =
      statvfs(sim::config().sdDir.c_str(), &vfs) == 0
          ? static_cast<unsigned long long>(vfs.f_blocks) * vfs.f_frsize / (1024 * 1024)
          : 0;
  if (ok) {
    std::snprintf(message, length, "OK %lluMB", std::min(mb, 32768ull));
  } else {
    std::snprintf(message, length, "write failed");
  }
  return ok;
}

// ---- IMU ----
// Gravity from the front end's tilt, and a burst of spin for a shake.

bool Imu::begin() {
  present_ = true;
  return true;
}

bool Imu::read(ImuSample& out) {
  static int burst = 0;
  if (sim::takeShake()) burst = 12;
  float roll = 0.0f;
  float pitch = 0.0f;
  sim::tilt(roll, pitch);
  const float r = roll * 0.01745329f;
  const float p = pitch * 0.01745329f;
  out = ImuSample{};
  out.ax = -std::sin(r);
  out.ay = -std::sin(p);
  out.az = std::sqrt(std::max(0.0f, 1.0f - out.ax * out.ax - out.ay * out.ay));
  if (burst > 0) {
    // Back and forth, as a hand shakes it.
    const float sign = (burst & 2) ? 1.0f : -1.0f;
    out.gz = 900.0f * sign;
    out.ax += 1.5f * sign;
    --burst;
  }
  return true;
}

// ---- Battery ----

esp_err_t batteryBegin() { return ESP_OK; }
// On USB, charged.
int batteryMillivolts() { return 4150; }

// ---- USB and DIN MIDI ----

namespace {
MidiHandler gUsbHandler = nullptr;
void* gUsbContext = nullptr;
bool gUsbUp = false;
char gUsbName[32] = "Cardputer";
midi::StreamParser gUsbParser;

void onMidiBytes(const uint8_t* bytes, int length) {
  midi::Event e;
  for (int i = 0; i < length; ++i) {
    if (gUsbParser.feed(bytes[i], e) && gUsbHandler) gUsbHandler(e, gUsbContext);
  }
}

int eventBytes(const midi::Event& e, uint8_t* out) {
  out[0] = e.status;
  out[1] = e.d1;
  out[2] = e.d2;
  if (e.status >= 0xF8) return 1;
  switch (e.status & 0xF0) {
    case 0xC0:
    case 0xD0: return 2;
    default: return 3;
  }
}
}  // namespace

void usbMidiSetNames(const char* product, const char*, const char*) {
  std::snprintf(gUsbName, sizeof(gUsbName), "%s", product);
}

esp_err_t usbMidiBegin(MidiHandler handler, void* context) {
  gUsbHandler = handler;
  gUsbContext = context;
  sim::midiOnReceive(onMidiBytes);
  gUsbUp = sim::midiBegin(gUsbName);
  return gUsbUp ? ESP_OK : ESP_FAIL;
}

bool usbMidiMounted() { return gUsbUp; }

bool usbMidiSend(const midi::Event& event) {
  if (!gUsbUp) return false;
  uint8_t bytes[3];
  sim::midiSend(bytes, eventBytes(event, bytes));
  return true;
}

void usbHandBackToSerialJtag() {}

// Nothing can be plugged in for USB MIDI host. Workshop Cardputer's port is always a host, so
// there it's a port with no 8mu on it; Bay Mud's is the computer's device, so host mode fails.
esp_err_t usbMidiHostBegin(MidiHandler, void*) {
  return sim::config().firmware == "cards" ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
}
void usbMidiHostSetSysexHandler(SysexHandler, void*) {}
UsbHostStatus usbMidiHostStatus() { return {}; }
bool usbMidiHostSend(const midi::Event&) { return false; }
bool usbMidiHostSendSysex(const uint8_t*, int) { return false; }

// No DIN port: sends go nowhere, as with nothing plugged into the board's.
esp_err_t dinMidiBegin(MidiHandler, void*) { return ESP_OK; }
bool dinMidiSend(const midi::Event&) { return true; }

// ---- The other firmware ----

namespace {
bool gBootOther = false;
}

FirmwareSlot otherFirmwareSlot(const char* name) {
  const sim::Config& c = sim::config();
  if (c.otherExe.empty() || access(c.otherExe.c_str(), X_OK) != 0) return FirmwareSlot::None;
  // Bay Mud is in the factory slot and Workshop Cardputer in ota_0, as on the board.
  if (std::strcmp(name, kWorkshopImageName) == 0 && c.firmware == "baymud") return FirmwareSlot::Ota0;
  if (std::strcmp(name, kBayMudImageName) == 0 && c.firmware == "cards") return FirmwareSlot::Factory;
  return FirmwareSlot::None;
}

esp_err_t bootOtherFirmwareNext() {
  if (sim::config().otherExe.empty()) return ESP_ERR_NOT_FOUND;
  gBootOther = true;
  return ESP_OK;
}

}  // namespace platform

esp_err_t i2c_master_probe(i2c_master_bus_handle_t, uint16_t address, int) {
  return address == board::kTca8418Address || address == board::kEs8311Address ? ESP_OK
                                                                               : ESP_ERR_NOT_FOUND;
}

// Read by sim::restart().
bool simBootOther() { return platform::gBootOther; }
