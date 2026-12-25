// Clackputer: a percussion instrument of keys, buttons and latches, with loops built up by
// playing the keyboard. A firmware of its own, sharing the Bay Mud app's drivers and UI.
#include <cstdio>
#include <cstring>

#include "../app/crash_log.h"
#include "../app/motion_task.h"
#include "../app/storage.h"
#include "clack/pages.h"
#include "clack/splash.h"
#include "clack/theme.h"
#include "clack_engine.h"
#include "clack_store.h"
#include "clack_system.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/battery.h"
#include "platform/display.h"
#include "platform/keyboard.h"
#include "platform/usb_midi.h"
#include "ui/app.h"
#include "ui/canvas.h"
#include "ui/screens.h"
#include "ui/theme.h"

namespace {

constexpr const char* kTag = "clack";
constexpr uint32_t kStartPauseMs = 600;
constexpr uint32_t kSplashMinMs = clack::ClackSplash::kAnimationMs + 300;
constexpr uint32_t kFrameMs = 40;

platform::Display gDisplay;
platform::Keyboard gKeyboard;
ui::Canvas gCanvas;
uint16_t gPalette[256];
clack_fw::Settings gSettings;
clack_fw::ClackSystem gSystem(gSettings, gDisplay);
ui::App gApp(gSystem, clack::kAppOptions);
clack::ClackSplash gSplash;
clack::Songs gSongs(clack_fw::board(), clack_fw::looper(), clack_fw::params());
clack::Pages gPages(clack::Desk{clack_fw::params(), clack_fw::looper(), gSongs, clack_fw::board()});

// Kept across a reset, so after a crash the next start can say how far it got.
constexpr uint32_t kStageMagic = 0x434C4143u;
RTC_NOINIT_ATTR uint32_t gStageMagic;
RTC_NOINIT_ATTR char gStage[16];

void setStage(const char* stage) {
  std::strncpy(gStage, stage, sizeof(gStage) - 1);
  gStage[sizeof(gStage) - 1] = '\0';
  gStageMagic = kStageMagic;
}

const char* resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_USB: return "USB";
    default: return "other";
  }
}

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void render() {
  gApp.tick(nowMs());
  gApp.draw(gCanvas);
  gDisplay.pushIndexed(gCanvas.pixels(), gPalette);
}

// A failed driver goes on the splash instead of stopping, so the rest still works.
void report(const char* name, esp_err_t err) {
  if (err == ESP_OK) return;
  ESP_LOGE(kTag, "%s failed: %s", name, esp_err_to_name(err));
  char line[40];
  std::snprintf(line, sizeof(line), "%s failed: %s", name, esp_err_to_name(err));
  gSplash.addMessage(line, ui::kBad);
  render();
}

}  // namespace

extern "C" void app_main(void) {
  const uint32_t bootMs = nowMs();
  clack::applyTheme();
  for (int i = 0; i < 256; ++i) {
    const uint16_t c = ui::paletteRgb565(static_cast<uint8_t>(i));
    gPalette[i] = static_cast<uint16_t>((c >> 8) | (c << 8));  // the panel takes big-endian
  }

  gDisplay.init();
  gDisplay.fillScreen(TFT_BLACK);

  const esp_err_t nvsErr = app::settingsBegin();
  gSettings = clack_fw::loadSettings();
  gSystem.applySettings();

  const uint32_t splashStartMs = bootMs + kStartPauseMs;
  gSplash.setStart(splashStartMs);
  gApp.showSplash(&gSplash);
  render();

  const esp_reset_reason_t reason = esp_reset_reason();
  if (reason != ESP_RST_POWERON && reason != ESP_RST_SW) {
    const bool known = gStageMagic == kStageMagic;
    gStage[sizeof(gStage) - 1] = '\0';
    char line[48];
    std::snprintf(line, sizeof(line), "Restarted by %s, last stage: %s", resetReasonName(reason),
                  known ? gStage : "unknown");
    ESP_LOGE(kTag, "%s", line);
    gSplash.addMessage(line, ui::kBad);
    char first[40];
    char second[40];
    const int lines = app::takeCrashLines(first, second, sizeof(first));
    if (lines > 0) gSplash.addMessage(first, ui::kBad);
    if (lines > 1) gSplash.addMessage(second, ui::kBad);
    render();
  } else {
    char unused[2];
    app::takeCrashLines(unused, unused, sizeof(unused));  // clears an old record
  }
  report("Settings", nvsErr);

  setStage("audio");
  const esp_err_t audioErr = clack_fw::audio().begin();
  report("Audio", audioErr);
  if (audioErr == ESP_OK) clack_fw::audio().setVolumeRegister(gSettings.volume);

  setStage("sounds");
  report("Sounds", clack_fw::soundBegin());
  setStage("storage");
  report("Storage", app::dataBegin());
  setStage("songs");
  gSongs.begin();

  setStage("usb");
  platform::usbMidiSetNames(clack::kName, "Clackputer MIDI", "Clackputer Log");
  report("USB", platform::usbMidiBegin(clack_fw::onUsbMidi, nullptr));
  setStage("battery");
  report("Battery", platform::batteryBegin());
  setStage("motion");
  if (!app::motionBegin()) ESP_LOGW(kTag, "no motion sensor");

  setStage("engine");
  if (audioErr == ESP_OK) report("Engine", clack_fw::audioStart());
  setStage("keyboard");
  const esp_err_t keyboardErr = gKeyboard.begin();
  report("Keyboard", keyboardErr);
  if (keyboardErr == ESP_OK) report("Keys", clack_fw::keysStart(gKeyboard));

  gPages.addTo(gApp);

  // Errors stay readable for a while; a clean start only waits out the animation.
  const bool waitForKey = gSettings.waitForKey;
  const uint32_t splashMs = gSplash.messageCount() > 0 && !waitForKey ? 4000 : kSplashMinMs;
  while (static_cast<int32_t>(nowMs() - splashStartMs) < static_cast<int32_t>(splashMs)) {
    render();
    vTaskDelay(pdMS_TO_TICKS(30));
  }
  if (waitForKey) {
    gSplash.setWaitForKey(true);
  } else {
    gApp.dismissSplash();
  }

  setStage("running");
  uint32_t lastDraw = 0;
  clack::KeyEvent event;
  for (;;) {
    while (clack_fw::nextKey(event)) {
      ui::RawKey key;
      key.key = event.key;
      key.pressed = event.pressed;
      key.fn = event.fn;
      key.shift = event.shift;
      gApp.handleKey(key);
      // Straight away, so a key pressed right after one that opens a dialog doesn't play.
      clack_fw::player().setFocus(gPages.focus(gApp));
    }
    const uint32_t now = nowMs();
    gSystem.saveIfDue(now, gSongs.playing());
    gSongs.tick(now);
    if (now - lastDraw >= kFrameMs) {
      lastDraw = now;
      render();
    }
    clack_fw::player().setFocus(gPages.focus(gApp));
#ifdef CLACK_BENCH
    // How it's doing as it's played.
    static uint32_t lastLog = 0;
    if (now - lastLog >= 2000) {
      lastLog = now;
      const clack_fw::EngineStats s = clack_fw::engineStats();
      ESP_LOGI(kTag, "cpu %d%% peak %d%%, %d voices, %u hits, %s, underruns %lu, key wait %luus, heap %u min %u, stack %d",
               s.cpuAverage, s.cpuPeak, s.voices, static_cast<unsigned>(clack_fw::looper().hitCount()),
               gSongs.playing() ? "playing" : "stopped",
               static_cast<unsigned long>(clack_fw::audio().underruns()),
               static_cast<unsigned long>(s.keyMicros), static_cast<unsigned>(esp_get_free_heap_size()),
               static_cast<unsigned>(esp_get_minimum_free_heap_size()), s.stackAudio);
    }
#endif
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
