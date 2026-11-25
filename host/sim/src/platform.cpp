// The Cardputer's drivers, on this computer: the window for the screen and keyboard, the
// sound card for the codec, a folder for the SD card, and a virtual MIDI port for USB.
#include <SDL.h>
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
#include "platform/audio_out.h"
#include "platform/battery.h"
#include "platform/din_midi.h"
#include "platform/display.h"
#include "platform/firmware_slot.h"
#include "platform/keyboard.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "platform/usb_midi_host.h"
#include "sim/sim.h"
#include "ui/canvas.h"

namespace platform {
namespace {

constexpr const char* kTag = "sim";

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

// ---- Audio ----

namespace {
// Enough queued to ride out the desktop's scheduling without much delay: about 24ms.
constexpr uint32_t kQueueBytes = AudioOut::kBlockFrames * 12 * sizeof(int16_t);
}  // namespace

esp_err_t AudioOut::begin(bool withMic) {
  if (out_) return ESP_OK;
  if (sim::config().mute) return ESP_OK;
  SDL_AudioSpec want = {};
  want.freq = static_cast<int>(kSampleRate);
  want.format = AUDIO_S16SYS;
  want.channels = 1;
  want.samples = 256;
  SDL_AudioSpec have = {};
  out_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
  if (!out_) {
    ESP_LOGE(kTag, "no audio output: %s", SDL_GetError());
    return ESP_ERR_NOT_FOUND;
  }
  SDL_PauseAudioDevice(out_, 0);
  if (withMic && sim::config().mic) {
    mic_ = SDL_OpenAudioDevice(nullptr, 1, &want, &have, 0);
    if (mic_) {
      SDL_PauseAudioDevice(mic_, 0);
    } else {
      ESP_LOGE(kTag, "no microphone: %s", SDL_GetError());
    }
  }
  return ESP_OK;
}

void AudioOut::write(const int16_t* mono) {
  sim::recordAudio(mono, kBlockFrames);
  if (!out_) {
    // No sound card: keep the board's pace anyway, so the tasks run in time. Against the
    // clock, since sleeps run long.
    constexpr int64_t kBlockUs = 1000000LL * kBlockFrames / kSampleRate;
    const int64_t now = esp_timer_get_time();
    if (nextUs_ == 0 || now - nextUs_ > 100000) nextUs_ = now;
    nextUs_ += kBlockUs;
    if (nextUs_ > now) std::this_thread::sleep_for(std::chrono::microseconds(nextUs_ - now));
    return;
  }
  while (SDL_GetQueuedAudioSize(out_) > kQueueBytes) {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  if (started_ && SDL_GetQueuedAudioSize(out_) == 0) {
    underruns_.fetch_add(1, std::memory_order_relaxed);
  }
  started_ = true;
  int16_t block[kBlockFrames];
  const float gain = gain_.load(std::memory_order_relaxed);
  for (int i = 0; i < kBlockFrames; ++i) {
    const float v = static_cast<float>(mono[i]) * gain;
    block[i] = static_cast<int16_t>(std::clamp(v, -32768.0f, 32767.0f));
  }
  SDL_QueueAudio(out_, block, sizeof(block));
}

bool AudioOut::read(int16_t* mono) {
  constexpr uint32_t kBytes = kBlockFrames * sizeof(int16_t);
  if (!mic_) return false;
  while (SDL_GetQueuedAudioSize(mic_) < kBytes) {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  if (SDL_DequeueAudio(mic_, mono, kBytes) != kBytes) return false;
  const float gain = micGain_.load(std::memory_order_relaxed);
  if (gain != 1.0f) {
    for (int i = 0; i < kBlockFrames; ++i) {
      const float v = static_cast<float>(mono[i]) * gain;
      mono[i] = static_cast<int16_t>(std::clamp(v, -32768.0f, 32767.0f));
    }
  }
  return true;
}

esp_err_t AudioOut::setMicGain(uint8_t, uint8_t) {
  // The computer's own input level stands in for the codec's PGA.
  return mic_ ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t AudioOut::setVolumeRegister(uint8_t value) {
  const float db = (static_cast<float>(value) - 191.0f) * 0.5f;
  gain_.store(value == 0 ? 0.0f : std::pow(10.0f, db / 20.0f), std::memory_order_relaxed);
  return out_ ? ESP_OK : ESP_ERR_INVALID_STATE;
}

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

// The computer is the USB host here, so host mode has nothing to plug into.
esp_err_t usbMidiHostBegin(MidiHandler, void*) { return ESP_ERR_NOT_SUPPORTED; }
UsbHostStatus usbMidiHostStatus() { return {}; }
bool usbMidiHostSend(const midi::Event&) { return false; }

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

// Read by sim::restart().
bool simBootOther() { return platform::gBootOther; }
