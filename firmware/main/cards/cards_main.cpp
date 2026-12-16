// Workshop Cardputer: browses Workshop Computer program cards and writes one to the card
// in a Computer over USB. A firmware of its own, sharing the Bay Mud app's drivers and UI.
#include <cstdio>
#include <cstring>

#include "../app/crash_log.h"
#include "cards/eightmu_screens.h"
#include "cards/net_screens.h"
#include "cards/screens.h"
#include "cards/splash.h"
#include "cards_keyboard.h"
#include "cards_store.h"
#include "cards_system.h"
#include "cards_worker.h"
#include "eightmu.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/battery.h"
#include "platform/display.h"
#include "platform/sd_card.h"
#include "platform/usb_picoboot.h"
#include "ui/app.h"
#include "ui/canvas.h"
#include "ui/screens.h"
#include "ui/theme.h"

namespace {

constexpr const char* kTag = "cards";
constexpr uint32_t kStartPauseMs = 600;
constexpr uint32_t kSplashMinMs = cards::WorkshopSplash::kAnimationMs + 300;
// As long as Bay Mud's, so holding ` from power-on works the same in both.
constexpr uint32_t kEscapeWindowMs = kStartPauseMs + 1200;
constexpr uint32_t kFrameMs = 50;

platform::Display gDisplay;
ui::Canvas gCanvas;
uint16_t gPalette[256];
wscards::Settings gSettings;
wscards::CardsSystem gSystem(gSettings, gDisplay);
ui::App gApp(gSystem, {cards::kBadge, false, false, ui::Manual::Workshop});
cards::WorkshopSplash gSplash;

wscards::Worker gWorker;
wscards::EightMu gEightMu;
cards::WriteScreen gWriteScreen(gWorker);
cards::CardScreen gCardScreen(gWorker, gWriteScreen);
cards::CardsScreen gCardsPage(gWorker, gCardScreen);
cards::FilesScreen gFilesPage(gWorker, gWriteScreen);
cards::ComputerScreen gComputerPage(gWorker);
cards::NetworkScreen gNetworkPage(gWorker);
cards::SystemPage gSystemPage;
cards::EightMuScreen gEightMuPage(gEightMu);

// Kept across a reset, so after a crash the next start can say how far it got.
constexpr uint32_t kStageMagic = 0x5354414Eu;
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

// Holding ` while the splash shows restarts into Bay Mud, before anything that could
// crash has started, so a Workshop Cardputer that can't get through start-up still has a
// way back without a computer. Bay Mud's own escape opens its mode menu, which leads here.
bool watchForEscape(wscards::Keyboard& keyboard, uint32_t untilMs) {
  bool escape = false;
  platform::KeyEvent event;
  uint32_t lastFrame = 0;
  while (nowMs() < untilMs) {
    while (keyboard.poll(event)) {
      if (event.key == '`' && event.pressed) escape = true;
    }
    if (nowMs() - lastFrame >= 30) {
      lastFrame = nowMs();
      render();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return escape;
}

}  // namespace

extern "C" void app_main(void) {
  const uint32_t bootMs = nowMs();
  for (int i = 0; i < 256; ++i) {
    const uint16_t c = ui::paletteRgb565(static_cast<uint8_t>(i));
    gPalette[i] = static_cast<uint16_t>((c >> 8) | (c << 8));  // the panel takes big-endian
  }

  gDisplay.init();
  gDisplay.fillScreen(TFT_BLACK);

  const esp_err_t nvsErr = wscards::storeBegin();
  gSettings = wscards::loadSettings();
  gSystem.applySettings();

  // The name is on the panel in the art.
  gSplash.setStatus("Cards for the Workshop Computer");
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

  setStage("keyboard");
  wscards::Keyboard keyboard;
  report("Keyboard", keyboard.begin());
  // Only with Bay Mud on the board, so Workshop Cardputer on its own starts no slower.
  const ui::OtherFirmware* other = gSystem.otherFirmware();
  if (other && watchForEscape(keyboard, bootMs + kEscapeWindowMs)) {
    char line[40];
    std::snprintf(line, sizeof(line), "Restarting into %s", other->name);
    gSplash.addMessage(line, ui::kInfo);
    render();
    gSystem.switchFirmware();
    std::snprintf(line, sizeof(line), "Can't start %s", other->name);
    gSplash.addMessage(line, ui::kBad);
    render();
  }
  setStage("battery");
  report("Battery", platform::batteryBegin());
  setStage("sd");
  const bool sd = platform::sdMount() == ESP_OK;
  gSystem.setSdStatus(sd ? "mounted" : "no card");

  setStage("worker");
  report("Worker", gWorker.begin());
  gSystem.setWorker(&gWorker);
  gSystem.setEightMu(&gEightMu);
  gApp.addPage(&gCardsPage);
  gApp.addPage(&gFilesPage);
  gApp.addPage(&gComputerPage);
  gApp.addPage(&gNetworkPage);
  gApp.addPage(&gSystemPage);
  gApp.addPage(&gEightMuPage);
  // A card's page can fetch its firmware, and shows the fetch on the Network page's
  // progress screen.
  gCardScreen.setNet(&gWorker, &gNetworkPage.jobScreen());
  gCardsPage.setNet(&gWorker);

  // Last, so a Computer already plugged in enumerates once everything else has its share
  // of the heap and the SD card has been read, as it would if it were plugged in later.
#ifndef CARDS_SKIP_USB_HOST
  setStage("usb host");
  report("USB host", platform::usbPicobootBegin());
  // The same port, with its own client: a MIDI device can be an 8mu while a Computer in
  // its boot ROM would be the card writer's.
  setStage("8mu");
  report("8mu", gEightMu.begin());
#endif

  // Errors stay readable for a while; a clean start only waits out the animation. Waiting
  // for a key leaves them up as long as needed, so it only waits out the animation, and
  // only with a keyboard to press.
  const bool waitForKey = gSettings.waitForKey && keyboard.ok();
  const uint32_t splashMs = gSplash.messageCount() > 0 && !waitForKey ? 4000 : kSplashMinMs;
  while (static_cast<int32_t>(nowMs() - splashStartMs) < static_cast<int32_t>(splashMs)) {
    render();
    vTaskDelay(pdMS_TO_TICKS(30));
  }
  if (waitForKey) {
    // The main loop runs underneath, and the next key press dismisses the splash.
    gSplash.setWaitForKey(true);
  } else {
    gApp.dismissSplash();
  }

  setStage("running");
  uint32_t lastDraw = 0;
  platform::KeyEvent event;
  for (;;) {
    while (keyboard.poll(event)) {
      ui::RawKey key;
      key.key = event.key;
      key.pressed = event.pressed;
      key.fn = event.fnHeld;
      key.shift = event.shiftHeld;
      gApp.handleKey(key);
    }
    const uint32_t now = nowMs();
    gSystem.saveIfDue(now);
#ifndef CARDS_SKIP_USB_HOST
    gEightMu.tick(now);
#endif
    if (now - lastDraw >= kFrameMs) {
      lastDraw = now;
      render();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
