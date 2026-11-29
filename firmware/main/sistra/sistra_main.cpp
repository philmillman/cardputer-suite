// Sistra Cardputer: a 16-track sampler and step sequencer. Samples come from the SD card
// and the built-in mic, and play from a pool in flash. A firmware of its own, sharing the
// Bay Mud app's drivers and UI.
#include <cstdio>
#include <cstring>

#include "../app/crash_log.h"
#include "../app/motion_task.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/battery.h"
#include "platform/display.h"
#include "platform/keyboard.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "sistra/pages.h"
#include "sistra/record_screen.h"
#include "sistra/samples_screen.h"
#include "sistra/studio.h"
#include "sistra/theme.h"
#include "sistra/splash.h"
#include "sistra/system_page.h"
#include "sistra_engine.h"
#include "sistra_store.h"
#include "sistra_system.h"
#include "ui/app.h"
#include "ui/canvas.h"
#include "ui/screens.h"
#include "ui/theme.h"

namespace {

constexpr const char* kTag = "sistra";
constexpr uint32_t kStartPauseMs = 600;
constexpr uint32_t kSplashMinMs = sistra::SistraSplash::kAnimationMs + 300;
constexpr uint32_t kFrameMs = 50;

platform::Display gDisplay;
ui::Canvas gCanvas;
uint16_t gPalette[256];
sistra_fw::Settings gSettings;
sistra_fw::SistraSystem gSystem(gSettings, gDisplay);
ui::App gApp(gSystem, {sistra::kBadge, false, true, ui::Manual::Sistra});
sistra::SistraSplash gSplash;

sistra::Studio gStudio(sistra_fw::backend());
sistra::PadsScreen gPads(gStudio);
sistra::PatternsScreen gPatternsPage(gStudio, gPads);
sistra::StepsScreen gStepsPage(gStudio, gPads);
sistra::SoundScreen gSoundPage(gStudio);
sistra::SamplesScreen gSamplesPage(sistra_fw::backend());
sistra::RecordScreen gRecordPage(gStudio);
sistra::MixerScreen gMixerPage(gStudio);
sistra::ProjectScreen gProjectPage(gStudio);
// The pool's fill, for the System page.
class PoolStatus : public sistra::PoolInfo {
 public:
  sistra::PoolSummary poolSummary() const override { return sistra_fw::poolSummary(); }
};
PoolStatus gPoolStatus;
sistra::SystemPage gSystemPage(&gPoolStatus);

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

}  // namespace

extern "C" void app_main(void) {
  const uint32_t bootMs = nowMs();
  // Sistra's colours, from its records, for every screen.
  sistra::applyTheme();
  for (int i = 0; i < 256; ++i) {
    const uint16_t c = ui::paletteRgb565(static_cast<uint8_t>(i));
    gPalette[i] = static_cast<uint16_t>((c >> 8) | (c << 8));  // the panel takes big-endian
  }

  gDisplay.init();
  gDisplay.fillScreen(TFT_BLACK);

  const esp_err_t nvsErr = sistra_fw::storeBegin();
  gSettings = sistra_fw::loadSettings();
  gSystem.applySettings();

  gSplash.setStatus("Portative Sampler");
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
  // With the mic, for recording.
  const esp_err_t audioErr = sistra_fw::audio().begin(true);
  report("Audio", audioErr);
  if (audioErr == ESP_OK) sistra_fw::audio().setVolumeRegister(gSettings.volume);

  setStage("keyboard");
  platform::Keyboard keyboard;
  report("Keyboard", keyboard.begin());
  setStage("usb");
  platform::usbMidiSetNames("Sistra Cardputer", "Sistra Cardputer MIDI", "Sistra Cardputer Log");
  report("USB", platform::usbMidiBegin(sistra_fw::onUsbMidi, nullptr));
  setStage("battery");
  report("Battery", platform::batteryBegin());
  setStage("motion");
  if (!app::motionBegin()) ESP_LOGW(kTag, "no motion sensor");
  setStage("sd");
  const bool sd = platform::sdMount() == ESP_OK;
  gSystem.setSdStatus(sd ? "mounted" : "no card");
  sistra_fw::setSdReady(sd);
  setStage("pool");
  report("Sample pool", sistra_fw::poolBegin());

  setStage("engine");
  if (audioErr == ESP_OK) report("Engine", sistra_fw::engineStart());

  setStage("project");
  gSamplesPage.setTarget(&gStudio);
  gStudio.begin();

  gApp.addPage(&gPatternsPage);
  gApp.addPage(&gStepsPage);
  gApp.addPage(&gSoundPage);
  gApp.addPage(&gSamplesPage);
  gApp.addPage(&gRecordPage);
  gApp.addPage(&gMixerPage);
  gApp.addPage(&gProjectPage);
  gApp.addPage(&gSystemPage);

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
    gStudio.tick(now);
    if (now - lastDraw >= kFrameMs) {
      lastDraw = now;
      render();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
