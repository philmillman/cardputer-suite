// What every front end shares: the screen the firmware draws, the keys it reads, restarts,
// recordings and scripts.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "freertos/task.h"
#include "key_script.h"
#include "png_writer.h"
#include "sim/sim.h"
#include "ui/keys.h"

extern "C" void app_main(void);
bool simBootOther();

namespace sim {
namespace {

std::mutex gScreenLock;
uint32_t gPixels[kWidth * kHeight] = {};
uint8_t gBacklight = 255;
std::atomic<uint32_t> gFrame{0};

std::mutex gKeyLock;
struct QueuedKey {
  platform::KeyEvent event;
  bool arrow = false;  // an arrow key: the Cardputer's arrow with Fn held
};
std::deque<QueuedKey> gKeys;
bool gFnHeld = false;
bool gShiftHeld = false;

std::atomic<bool> gRestart{false};
std::atomic<bool> gQuit{false};
std::mutex gRestartLock;
std::string gRestartExe;

std::mutex gRecordLock;
FILE* gRecord = nullptr;
uint32_t gRecordFrames = 0;

constexpr char kLayout[4][14] = {
    {'`', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', platform::kKeyDelete},
    {platform::kKeyTab, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\\'},
    {platform::kKeyFn, platform::kKeyShift, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'',
     platform::kKeyEnter},
    {platform::kKeyCtrl, platform::kKeyOpt, platform::kKeyAlt, 'z', 'x', 'c', 'v', 'b', 'n', 'm',
     ',', '.', '/', ' '},
};

void put32(FILE* f, uint32_t v) {
  const uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
  std::fwrite(b, 1, 4, f);
}

void put16(FILE* f, uint16_t v) {
  const uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)};
  std::fwrite(b, 1, 2, f);
}

// A 32kHz mono 16-bit WAV header, for `frames` frames.
void wavHeader(FILE* f, uint32_t frames) {
  std::fseek(f, 0, SEEK_SET);
  std::fwrite("RIFF", 1, 4, f);
  put32(f, 36 + frames * 2);
  std::fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put16(f, 1);
  put16(f, 1);
  put32(f, 32000);
  put32(f, 64000);
  put16(f, 2);
  put16(f, 16);
  std::fwrite("data", 1, 4, f);
  put32(f, frames * 2);
}

void saveShot(const std::string& path) {
  constexpr int kScale = 2;
  std::vector<uint32_t> pixels(kWidth * kHeight);
  uint8_t backlight;
  copyPixels(pixels.data(), backlight);
  std::vector<uint8_t> rgb(static_cast<size_t>(kWidth * kScale) * kHeight * kScale * 3);
  for (int y = 0; y < kHeight * kScale; ++y) {
    for (int x = 0; x < kWidth * kScale; ++x) {
      const uint32_t p = pixels[(y / kScale) * kWidth + x / kScale];
      uint8_t* o = &rgb[(static_cast<size_t>(y) * kWidth * kScale + x) * 3];
      o[0] = static_cast<uint8_t>(p >> 16);
      o[1] = static_cast<uint8_t>(p >> 8);
      o[2] = static_cast<uint8_t>(p);
    }
  }
  if (png::write(path.c_str(), kWidth * kScale, kHeight * kScale, rgb)) {
    std::fprintf(stderr, "Saved %s\n", path.c_str());
  } else {
    std::fprintf(stderr, "Couldn't save %s\n", path.c_str());
  }
}

void press(char key, bool pressed) {
  platform::KeyEvent k;
  k.key = key;
  k.pressed = pressed;
  pushKey(k, false);
}

}  // namespace

Config& config() {
  static Config c;
  return c;
}

// ---- The screen ----

void putPixels(const uint32_t* rgb) {
  std::lock_guard<std::mutex> lock(gScreenLock);
  std::memcpy(gPixels, rgb, sizeof(gPixels));
  gFrame.fetch_add(1);
}

void setBacklight(uint8_t level) {
  std::lock_guard<std::mutex> lock(gScreenLock);
  gBacklight = level;
  gFrame.fetch_add(1);
}

void copyPixels(uint32_t* out, uint8_t& backlight) {
  std::lock_guard<std::mutex> lock(gScreenLock);
  std::memcpy(out, gPixels, sizeof(gPixels));
  backlight = gBacklight;
}

uint32_t frameCount() { return gFrame.load(); }

float perceivedBacklight(uint8_t level) {
  const float y = static_cast<float>(level) / 255.0f;
  return y > 0.008856f ? 1.16f * std::cbrt(y) - 0.16f : 9.033f * y;
}

// ---- Keys ----

bool place(char key, uint8_t& row, uint8_t& col) {
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 14; ++c) {
      if (kLayout[r][c] == key) {
        row = static_cast<uint8_t>(r);
        col = static_cast<uint8_t>(c);
        return true;
      }
    }
  }
  return false;
}

namespace {
std::atomic<float> gRoll{0.0f};
std::atomic<float> gPitch{0.0f};
std::atomic<int> gShakes{0};
}  // namespace

void setTilt(float rollDegrees, float pitchDegrees) {
  gRoll.store(rollDegrees);
  gPitch.store(pitchDegrees);
}

void tilt(float& rollDegrees, float& pitchDegrees) {
  rollDegrees = gRoll.load();
  pitchDegrees = gPitch.load();
}

void shake() { gShakes.fetch_add(1); }

bool takeShake() {
  int n = gShakes.load();
  while (n > 0) {
    if (gShakes.compare_exchange_weak(n, n - 1)) return true;
  }
  return false;
}

void pushKey(const platform::KeyEvent& event, bool arrow) {
  platform::KeyEvent k = event;
  place(k.key, k.row, k.col);
  std::lock_guard<std::mutex> lock(gKeyLock);
  gKeys.push_back({k, arrow});
}

bool popKey(platform::KeyEvent& event) {
  std::lock_guard<std::mutex> lock(gKeyLock);
  if (gKeys.empty()) return false;
  const QueuedKey q = gKeys.front();
  gKeys.pop_front();
  event = q.event;
  // As the board's driver does: Fn and Shift are held from their own events.
  if (event.key == platform::kKeyFn) gFnHeld = event.pressed;
  if (event.key == platform::kKeyShift) gShiftHeld = event.pressed;
  event.fnHeld = gFnHeld || q.arrow;
  event.shiftHeld = gShiftHeld;
  return true;
}

// ---- Starting, restarting and quitting ----

void startFirmware() {
  xTaskCreatePinnedToCore([](void*) { app_main(); }, "main", 8192, nullptr, 1, nullptr, 0);
}

void restart(const char* nextExe) {
  {
    std::lock_guard<std::mutex> lock(gRestartLock);
    if (nextExe) {
      gRestartExe = nextExe;
    } else if (simBootOther()) {
      gRestartExe = config().otherExe;
    }
  }
  gRestart.store(true);
  for (;;) std::this_thread::sleep_for(std::chrono::hours(1));
}

bool restartRequested(std::string& exe) {
  if (!gRestart.load()) return false;
  std::lock_guard<std::mutex> lock(gRestartLock);
  exe = gRestartExe;
  return true;
}

bool quitRequested() { return gQuit.load(); }

// ---- Recording ----

bool startRecording(const std::string& path) {
  std::lock_guard<std::mutex> lock(gRecordLock);
  gRecord = std::fopen(path.c_str(), "wb");
  if (gRecord) wavHeader(gRecord, 0);
  return gRecord != nullptr;
}

void recordAudio(const int16_t* mono, int frames) {
  std::lock_guard<std::mutex> lock(gRecordLock);
  if (!gRecord) return;
  std::fwrite(mono, sizeof(int16_t), static_cast<size_t>(frames), gRecord);
  gRecordFrames += static_cast<uint32_t>(frames);
}

void finishRecording() {
  std::lock_guard<std::mutex> lock(gRecordLock);
  if (!gRecord) return;
  wavHeader(gRecord, gRecordFrames);
  std::fclose(gRecord);
  gRecord = nullptr;
}

// ---- Scripts ----

void runScript(std::string script) {
  std::string word;
  script += ' ';
  for (char ch : script) {
    if (ch != ' ') {
      word += ch;
      continue;
    }
    if (word.empty()) continue;
    if (word[0] == '@') {
      std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(word.c_str() + 1)));
    } else if (word == "plug") {
      togglePicoboot();
    } else if (word.rfind("shot=", 0) == 0) {
      // A moment for the next frame to be drawn.
      std::this_thread::sleep_for(std::chrono::milliseconds(150));
      saveShot(word.substr(5));
    } else {
      for (const ui::RawKey& k : parseKeys(word.c_str())) {
        if (k.fn) press(platform::kKeyFn, true);
        if (k.shift) press(platform::kKeyShift, true);
        press(k.key, true);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        press(k.key, false);
        if (k.shift) press(platform::kKeyShift, false);
        if (k.fn) press(platform::kKeyFn, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
      }
    }
    word.clear();
  }
  gQuit.store(true);
}

}  // namespace sim
