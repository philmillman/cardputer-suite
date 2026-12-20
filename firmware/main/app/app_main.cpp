// The app: boots into the mode used last, with the shared System page in every mode.
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#include "board_system.h"
#include "crash_log.h"
#include "engine.h"
#include "motion_task.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "platform/din_midi.h"
#include "platform/battery.h"
#include "platform/display.h"
#include "platform/keyboard.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "platform/usb_midi_host.h"
#include "storage.h"
#include "synth/dsp_tables.h"
#include "ui/app.h"
#include "ui/canvas.h"
#include "ui/device_store.h"
#include "ui/guitar_screens.h"
#include "ui/guitar_synth.h"
#include "ui/lfo_screens.h"
#include "ui/profiles.h"
#include "ui/screens.h"
#include "ui/seq_screens.h"
#include "ui/theme.h"

namespace {

constexpr const char* kTag = "app";
// A moment of black screen before the animation and its sound start.
constexpr uint32_t kStartPauseMs = 600;
// The splash stays up at least this long after the pause: the animation and a moment on
// the final frame. The escape key has the first part of it.
constexpr uint32_t kSplashMinMs = ui::BayMudSplash::kAnimationMs + 300;
constexpr uint32_t kEscapeWindowMs = kStartPauseMs + 1200;
constexpr uint32_t kFrameMs = 50;

platform::Display gDisplay;
ui::Canvas gCanvas;
uint16_t gPalette[256];
ui::Settings gSettings;
app::BoardSystem gSystem(gSettings, gDisplay);
ui::App gApp(gSystem);
ui::BayMudSplash gSplash;

ui::GuitarSynth gGuitar(app::synthBackend());
ui::PerformScreen gPerformPage(gGuitar);
ui::SoundScreen gSoundPage(gGuitar);
ui::GuitarSetupScreen gGuitarPage(gGuitar);
ui::LearnScreen gLearnPage(gGuitar);
ui::MonitorScreen gMonitorPage(gGuitar);
ui::KeysScreen gKeysPage(gGuitar);
ui::ModScreen gModPage(gGuitar);
ui::PatternsScreen gPatternsPage(app::seqMode());
ui::StepsScreen gStepsPage(app::seqMode());
ui::TrackScreen gTrackPage(app::seqMode());
ui::MixerScreen gMixerPage(app::seqMode());
ui::ProjectScreen gProjectPage(app::seqMode());
ui::LfoPickerScreen gLfoPicker(app::lfoMode());
// Device charts and setups from /midi on the SD card, for LFO mode.
ui::FolderDeviceStore gDevices;
ui::LfoSlotsScreen gLfoSlotsPage(app::lfoMode(), gLfoPicker);
ui::LfoEditScreen gLfoEditPage(app::lfoMode(), gLfoPicker);
ui::LfoScopeScreen gLfoScopePage(app::lfoMode());
ui::LfoClockScreen gLfoClockPage(app::lfoMode());
ui::LfoProjectScreen gLfoProjectPage(app::lfoMode());
ui::SystemScreen gSystemPage;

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

// Holding ` while the splash shows forces USB device mode and opens the mode menu, so a
// board saved in host mode can always get back to a computer.
bool watchForEscape(platform::Keyboard& keyboard, uint32_t untilMs) {
  bool escape = false;
  platform::KeyEvent event;
  uint32_t lastFrame = 0;
  while (nowMs() < untilMs) {
    while (keyboard.poll(event)) {
      if (event.key == '`' && event.pressed) escape = true;
    }
    // The splash animates meanwhile.
    if (nowMs() - lastFrame >= 30) {
      lastFrame = nowMs();
      render();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  return escape;
}

void addPages(ui::Mode mode) {
  switch (mode) {
    case ui::Mode::Sequencer:
      gApp.addPage(&gPatternsPage);
      gApp.addPage(&gStepsPage);
      gApp.addPage(&gTrackPage);
      gApp.addPage(&gMixerPage);
      gApp.addPage(&gProjectPage);
      break;
    case ui::Mode::Lfo:
      gApp.addPage(&gLfoSlotsPage);
      gApp.addPage(&gLfoEditPage);
      gApp.addPage(&gLfoScopePage);
      gApp.addPage(&gLfoClockPage);
      gApp.addPage(&gLfoProjectPage);
      break;
    default:
      gApp.addPage(&gPerformPage);
      gApp.addPage(&gSoundPage);
      gApp.addPage(&gGuitarPage);
      gApp.addPage(&gLearnPage);
      gApp.addPage(&gMonitorPage);
      gApp.addPage(&gKeysPage);
      gApp.addPage(&gModPage);
      break;
  }
  gApp.addPage(&gSystemPage);
}

// ---- Sequencer working copy ----

// Edits come in bursts, so the working copy waits for a pause before it's written.
constexpr uint32_t kProjectSaveDelayMs = 5000;
bool gProjectDirty = false;
uint32_t gProjectChangedAt = 0;

void saveProjectIfDue(uint32_t now) {
  if (app::seqMode().takeDirty()) {
    gProjectDirty = true;
    gProjectChangedAt = now;
  }
  if (!gProjectDirty || now - gProjectChangedAt < kProjectSaveDelayMs) return;
  gProjectDirty = false;
  if (!app::seqMode().saveSlot(0)) {
    ESP_LOGE(kTag, "saving the working project failed");
    gApp.toast("Couldn't save the project");
  }
}

// ---- LFO mode ----

constexpr const char* kLfoSettingsKey = "lfo";
bool gLfoDirty = false;
uint32_t gLfoChangedAt = 0;

void loadLfoSettings() {
  uint8_t blob[ui::LfoMode::kSettingsBlobSize];
  const int n = app::loadBlob(kLfoSettingsKey, blob, sizeof(blob));
  if (n > 0) app::lfoMode().decodeSettings(blob, n);
}

void saveLfoIfDue(uint32_t now) {
  ui::LfoMode& lfo = app::lfoMode();
  if (lfo.takeSettingsDirty()) {
    uint8_t blob[ui::LfoMode::kSettingsBlobSize];
    app::saveBlob(kLfoSettingsKey, blob, lfo.encodeSettings(blob, sizeof(blob)));
  }
  if (lfo.takeDirty()) {
    gLfoDirty = true;
    gLfoChangedAt = now;
  }
  if (!gLfoDirty || now - gLfoChangedAt < kProjectSaveDelayMs) return;
  gLfoDirty = false;
  if (!lfo.saveWorking()) gApp.toast("Couldn't save the LFO slots");
}

// ---- Guitar Synth state ----

constexpr const char* kUserPresetsFile = "user_presets.bin";
constexpr const char* kSoundKey = "sound";
constexpr const char* kGuitarKey = "guitar";
constexpr const char* kLearnKey = "learn";
// The sound changes with every macro step and every learned CC, so it waits for a pause.
constexpr uint32_t kSoundSaveDelayMs = 2000;
uint32_t gSoundChangedAt = 0;
bool gSoundDirty = false;

// The user presets are whole sounds, about 11KB saved, so their buffer only lives while
// they're read or written.
constexpr int kSmallBlobMax = 128;  // the sound, guitar and learn blobs
static_assert(ui::GuitarSynth::kSoundBlobSize <= kSmallBlobMax &&
              ui::GuitarSynth::kGuitarBlobSize <= kSmallBlobMax &&
              ui::GuitarSynth::kLearnBlobSize <= kSmallBlobMax);

std::unique_ptr<uint8_t[]> userPresetBuffer() {
  return std::unique_ptr<uint8_t[]>(new (std::nothrow) uint8_t[ui::GuitarSynth::kUserBlobSize]);
}

void loadGuitarState() {
  static uint8_t buffer[kSmallBlobMax];
  int n = 0;
  if (auto users = userPresetBuffer()) {
    n = app::loadFile(kUserPresetsFile, users.get(), ui::GuitarSynth::kUserBlobSize);
    if (n > 0) gGuitar.decodeUserPresets(users.get(), n);
  }
  // After the user presets, since the sound may be one of them.
  if ((n = app::loadBlob(kSoundKey, buffer, sizeof(buffer))) > 0) gGuitar.decodeSound(buffer, n);
  if ((n = app::loadBlob(kGuitarKey, buffer, sizeof(buffer))) > 0) gGuitar.decodeGuitar(buffer, n);
  if ((n = app::loadBlob(kLearnKey, buffer, sizeof(buffer))) > 0) gGuitar.decodeLearn(buffer, n);
  gGuitar.takeDirty();
}

void saveGuitarState(uint32_t now) {
  static uint8_t buffer[kSmallBlobMax];
  const uint8_t dirty = gGuitar.takeDirty();
  if (dirty & ui::GuitarSynth::kDirtyUserPresets) {
    auto users = userPresetBuffer();
    const int n = users ? gGuitar.encodeUserPresets(users.get(), ui::GuitarSynth::kUserBlobSize) : 0;
    const esp_err_t err = n > 0 ? app::saveFile(kUserPresetsFile, users.get(), n) : ESP_ERR_NO_MEM;
    if (err != ESP_OK) {
      ESP_LOGE(kTag, "saving user presets: %s", esp_err_to_name(err));
      gApp.toast("Couldn't save presets");
    }
  }
  if (dirty & ui::GuitarSynth::kDirtyGuitar) {
    app::saveBlob(kGuitarKey, buffer, gGuitar.encodeGuitar(buffer, sizeof(buffer)));
  }
  if (dirty & ui::GuitarSynth::kDirtyLearn) {
    app::saveBlob(kLearnKey, buffer, gGuitar.encodeLearn(buffer, sizeof(buffer)));
  }
  if (dirty & ui::GuitarSynth::kDirtySound) {
    gSoundDirty = true;
    gSoundChangedAt = now;
  }
  if (gSoundDirty && now - gSoundChangedAt >= kSoundSaveDelayMs) {
    gSoundDirty = false;
    app::saveBlob(kSoundKey, buffer, gGuitar.encodeSound(buffer, sizeof(buffer)));
  }
}

}  // namespace

extern "C" void app_main(void) {
  const uint32_t bootMs = nowMs();
  synth::initDspTables();
  for (int i = 0; i < 256; ++i) {
    const uint16_t c = ui::paletteRgb565(static_cast<uint8_t>(i));
    gPalette[i] = static_cast<uint16_t>((c >> 8) | (c << 8));  // the panel takes big-endian
  }

  gDisplay.init();
  gDisplay.fillScreen(TFT_BLACK);

  const esp_err_t nvsErr = app::settingsBegin();
  gSettings = app::loadSettings();
  gDisplay.setBrightness(static_cast<uint8_t>(gSettings.brightness * 255 / 100));

  char line[48];
  std::snprintf(line, sizeof(line), "Starting %s", ui::modeName(gSettings.mode));
  gSplash.setStatus(line);
  gSplash.setHint("Hold ` for modes and USB device");
  const uint32_t splashStartMs = bootMs + kStartPauseMs;
  gSplash.setStart(splashStartMs);
  gApp.showSplash(&gSplash);
  render();

  const esp_reset_reason_t reason = esp_reset_reason();
  if (reason != ESP_RST_POWERON && reason != ESP_RST_SW) {
    const bool known = gStageMagic == kStageMagic;
    gStage[sizeof(gStage) - 1] = '\0';
    ESP_LOGE(kTag, "Restarted by %s, last stage %s", resetReasonName(reason),
             known ? gStage : "unknown");
    std::snprintf(line, sizeof(line), "Restarted by %s, last stage: %s", resetReasonName(reason),
                  known ? gStage : "unknown");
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
  // Before the drivers take their share of the heap, so there's one block big enough.
  report("Synth", app::engineReserve(gSettings.mode));

  // Audio starts early, in every mode, so the startup sound can play with the animation.
  setStage("audio");
  const esp_err_t audioErr = app::audio().begin();
  report("Audio", audioErr);
  if (audioErr == ESP_OK) {
    app::audio().setVolumeRegister(gSettings.volume);
    // "Bay" as the logo pops out of the skull.
    if (gSettings.startupSound) app::playStartupSound(splashStartMs + 450);
  }

  setStage("keyboard");
  platform::Keyboard keyboard;
  report("Keyboard", keyboard.begin());

  const bool escape = watchForEscape(keyboard, bootMs + kEscapeWindowMs);
  if (escape && gSettings.usbRole != ui::UsbRole::Device) {
    gSettings.usbRole = ui::UsbRole::Device;
    app::saveSettings(gSettings);
  }
  if (escape) {
    gSplash.addMessage("USB device mode, opening modes", ui::kInfo);
    render();
  }

  const bool host = gSettings.usbRole == ui::UsbRole::Host;
  app::engineSetUsbHost(host);
  // Host mode waits until the rest of startup is done, below.
  if (!host) {
    setStage("usb");
    report("USB", platform::usbMidiBegin(app::onUsbMidi, nullptr));
  }
  setStage("din");
  report("DIN", platform::dinMidiBegin(app::onDinMidi, nullptr));
  setStage("data");
  report("Flash storage", app::dataBegin());
  // After NVS, where its level is kept. No IMU isn't an error worth a message.
  setStage("motion");
  if (!app::motionBegin()) ESP_LOGW(kTag, "no motion sensor");
  setStage("battery");
  report("Battery", platform::batteryBegin());
  setStage("sd");
  const bool sd = platform::sdMount() == ESP_OK;
  gSystem.setSdStatus(sd ? "mounted" : "no card");
  if (sd) {
    setStage("profiles");
    char error[48];
    const int loaded = app::loadProfiles(ui::profiles(), error, sizeof(error));
    ESP_LOGI(kTag, "loaded %d synth profiles", loaded);
    if (error[0]) {
      char message[64];
      std::snprintf(message, sizeof(message), "Profile %s", error);
      gSplash.addMessage(message);
      render();
    }
    // Only LFO mode uses the device charts so far. They come after the text profiles, so
    // a sequencer project's profile numbers never see them.
    if (gSettings.mode == ui::Mode::Lfo) {
      setStage("devices");
      const int devices = gDevices.scan("/sd/midi");
      for (int i = 0; i < devices; ++i) {
        if (!ui::profiles().addDevice(gDevices.deviceName(i), i)) break;
      }
      const int problems = gDevices.check(error, sizeof(error));
      ESP_LOGI(kTag, "found %d device charts, %d with problems", devices, problems);
      if (problems) {
        char message[64];
        std::snprintf(message, sizeof(message), "MIDI %s", error);
        gSplash.addMessage(message);
        render();
      }
      app::lfoMode().setDeviceStore(&gDevices);
    }
  }
  gSystem.applySettings();

  setStage("engines");
  const bool guitarMode = gSettings.mode == ui::Mode::GuitarSynth;
  const bool seqMode = gSettings.mode == ui::Mode::Sequencer;
  // The Sequencer's tracks can copy the user presets' sounds, so it reads them too.
  if (guitarMode || seqMode) loadGuitarState();
  app::engineStart(gSettings.mode);
  app::engineSetFastCc(gSettings.fastCc);
  if (guitarMode) gGuitar.begin();
  app::seqMode().setSoundLibrary(&gGuitar);
  if (seqMode) app::seqMode().begin();
  const bool lfoMode = gSettings.mode == ui::Mode::Lfo;
  if (lfoMode) {
    loadLfoSettings();
    app::lfoMode().begin();
  }
  addPages(gSettings.mode);

  // A device plugged in at power-on enumerates as soon as the host starts. Started early,
  // that landed in the middle of reading the device charts from SD, and an H4MIDI running
  // from the Cardputer's power crashed every start that way, while plugging it in later
  // was fine. Starting here makes power-on look like plugging it in once the board is up.
  if (host) {
    setStage("usb host");
    report("USB host", platform::usbMidiHostBegin(app::onUsbMidi, nullptr));
  }

  // Errors stay readable for a while; a clean start only waits out the minimum. Waiting
  // for a key leaves them up as long as needed, so it only waits out the animation. The
  // escape key already said where to go, so that doesn't wait.
  const bool waitForKey = gSettings.waitForKey && !escape;
  const bool errors = gSplash.messageCount() > (escape ? 1 : 0);
  const uint32_t splashMs = errors && !waitForKey ? 4000 : kSplashMinMs;
  while (static_cast<int32_t>(nowMs() - splashStartMs) < static_cast<int32_t>(splashMs)) {
    render();
    vTaskDelay(pdMS_TO_TICKS(30));
  }
  if (waitForKey) {
    // The main loop runs underneath, and the next key press dismisses the splash.
    gSplash.setStatus(ui::modeName(gSettings.mode));
    gSplash.setWaitForKey(true);
  } else {
    gApp.dismissSplash();
  }
  if (escape) gApp.openModeMenu();

  setStage("running");
  uint32_t lastDraw = 0;
  platform::KeyEvent event;
  for (;;) {
    while (keyboard.poll(event)) {
      if (event.pressed) gSystem.setLastKey(event.row, event.col);
      ui::RawKey key;
      key.key = event.key;
      key.pressed = event.pressed;
      key.fn = event.fnHeld;
      key.shift = event.shiftHeld;
      gApp.handleKey(key);
    }
    const uint32_t now = nowMs();
    if (guitarMode) {
      midi::Event e;
      ui::MidiSource source;
      while (app::popUiMidi(e, source)) gGuitar.onMidi(e, source);
      saveGuitarState(now);
    }
    if (seqMode) saveProjectIfDue(now);
    if (lfoMode) saveLfoIfDue(now);
    gSystem.saveIfDue(now);
    if (now - lastDraw >= kFrameMs) {
      lastDraw = now;
      if (lfoMode) app::lfoMode().sample();  // the scope's history, whichever page is up
      render();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
