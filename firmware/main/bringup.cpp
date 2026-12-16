// Bring-up firmware: exercises each piece of the Cardputer-ADV for docs/bringup.md.
// This isn't the final app. The Guitar Synth and Sequencer UIs replace it later.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/motion_task.h"
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi/spsc_queue.h"
#include "midi/sysex.h"
#include "platform/audio_out.h"
#include "platform/din_midi.h"
#include "platform/display.h"
#include "platform/keyboard.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "platform/usb_midi_host.h"
#include "seq/sequencer.h"
#include "soc/rtc_cntl_reg.h"
#include "synth/dsp_tables.h"
#include "synth/guitar_input.h"
#include "synth/synth.h"

namespace {

constexpr const char* kTag = "bringup";
constexpr uint32_t kCpuHz = 240000000;
constexpr uint32_t kCyclesPerBlock =
    kCpuHz / platform::AudioOut::kSampleRate * platform::AudioOut::kBlockFrames;
constexpr float kBlockMs = 1000.0f * synth::kBlockSize / platform::AudioOut::kSampleRate;

using EventQueue = midi::SpscQueue<midi::Event, 128>;

// Each source gets its own queue, because a queue only allows one writer.
EventQueue gUsbToAudio;
EventQueue gDinToAudio;
EventQueue gKeysToAudio;
EventQueue gUsbToSeq;

platform::AudioOut gAudio;
synth::Synth gSynth;
synth::GuitarInput gInput(gSynth);
platform::Display gDisplay;

// Fn+h picks the USB role for the next boot. A power-on always starts as a USB device, so
// the board stays reachable from a computer.
constexpr uint32_t kUsbModeMagic = 0x484F5354u;
RTC_NOINIT_ATTR uint32_t gUsbModeMagic;
RTC_NOINIT_ATTR uint32_t gUsbHostNext;
bool gHostMode = false;

bool usbSend(const midi::Event& e) {
  return gHostMode ? platform::usbMidiHostSend(e) : platform::usbMidiSend(e);
}

class UsbSink : public midi::Sink {
 public:
  void send(const midi::Event& e) override { usbSend(e); }
};
UsbSink gUsbSink;
seq::Project gProject;
seq::Sequencer gSequencer(gProject, gUsbSink);

std::atomic<int> gPresetRequest{0};
std::atomic<bool> gToneOn{false};
std::atomic<bool> gHoldSixVoices{false};
std::atomic<bool> gPanic{false};
std::atomic<bool> gSeqToggle{false};
std::atomic<uint32_t> gUsbEvents{0};
std::atomic<uint32_t> gDinEvents{0};
std::atomic<uint32_t> gLastUsbEvent{0};

// The 8mu config probe: ask for the controller's settings, and show what comes back.
// Request info is 0x1F; the reply is 0x0F, and its 122 bytes are the device options and
// the bank that's selected now.
constexpr uint8_t kEightMuDeviceId = 6;
constexpr uint8_t kEightMuRequest[] = {0xF0, 0x7D, 0x00, 0x00, 0x1F, 0xF7};
std::atomic<uint32_t> gSysexMessages{0};
std::atomic<uint32_t> gConfigRequests{0};
std::atomic<uint32_t> gEightMuLength{0};
std::atomic<uint32_t> gEightMuVersion{0};
std::atomic<uint32_t> gEightMuLastRequestMs{0};
std::atomic<uint8_t> gEightMuBank{0xFF};
std::atomic<bool> gEightMuSeen{false};
std::atomic<bool> gEightMuV1{false};
std::atomic<uint32_t> gPeakCycles{0};
std::atomic<uint32_t> gAverageCycles{0};
std::atomic<int> gActiveVoices{0};

void onUsbMidi(const midi::Event& e, void*) {
  gUsbEvents.fetch_add(1, std::memory_order_relaxed);
  gLastUsbEvent.store((uint32_t{e.status} << 16) | (uint32_t{e.d1} << 8) | e.d2,
                      std::memory_order_relaxed);
  if (e.isRealtime()) {
    gUsbToSeq.push(e);
  } else {
    gUsbToAudio.push(e);
  }
}

void onDinMidi(const midi::Event& e, void*) {
  gDinEvents.fetch_add(1, std::memory_order_relaxed);
  gDinToAudio.push(e);
}

void onUsbSysex(const uint8_t* data, int length, void*) {
  gSysexMessages.fetch_add(1, std::memory_order_relaxed);
  if (length < 25 || data[0] != 0xF0 || data[1] != 0x7D || data[2] != 0x00 ||
      data[3] != 0x00 || data[4] != 0x0F || data[5] != kEightMuDeviceId ||
      data[length - 1] != 0xF7) {
    return;
  }

  gEightMuVersion.store((uint32_t{data[6]} << 16) | (uint32_t{data[7]} << 8) | data[8],
                        std::memory_order_relaxed);
  gEightMuBank.store(data[24], std::memory_order_relaxed);
  gEightMuV1.store(data[18] == 'S' && data[19] == 'A' && data[20] == 'M' && data[21] == 'D',
                   std::memory_order_relaxed);
  gEightMuLength.store(static_cast<uint32_t>(length), std::memory_order_relaxed);
  gEightMuSeen.store(true, std::memory_order_relaxed);
  ESP_LOGI(kTag, "8mu config: %d bytes, id %u, firmware %u.%u.%u, bank %u, %s", length, data[5],
           data[6], data[7], data[8], data[24],
           (data[18] == 'S' && data[19] == 'A' && data[20] == 'M' && data[21] == 'D') ? "v1"
                                                                                     : "v2");
}

void requestEightMuConfig() {
  if (!platform::usbMidiHostSendSysex(kEightMuRequest, sizeof(kEightMuRequest))) return;
  gConfigRequests.fetch_add(1, std::memory_order_relaxed);
}

void updateSixVoiceTest(bool hold, bool& holding) {
  if (hold == holding) return;
  holding = hold;
  if (hold) {
    for (uint8_t i = 0; i < synth::kVoices; ++i) {
      gSynth.noteOnString(i, i, static_cast<uint8_t>(40 + i * 5), 100);
    }
  } else {
    gSynth.allNotesOff();
  }
}

void audioTask(void*) {
  gSynth.prepare(platform::AudioOut::kSampleRate);
  gSynth.setPreset(synth::factoryPreset(0));
  gInput.configure(synth::GuitarConfig{});

  int16_t block[synth::kBlockSize];
  int preset = 0;
  bool holding = false;
  float tonePhase = 0.0f;
  uint32_t peak = 0;
  uint64_t total = 0;
  uint32_t blocks = 0;
  uint32_t blocksWritten = 0;

  for (;;) {
    midi::Event e;
    while (gUsbToAudio.pop(e)) gInput.handle(e);
    while (gDinToAudio.pop(e)) gInput.handle(e);
    while (gKeysToAudio.pop(e)) gInput.handle(e);

    const int wanted = gPresetRequest.load(std::memory_order_relaxed);
    if (wanted != preset) {
      preset = wanted;
      gSynth.setPreset(synth::factoryPreset(preset));
      holding = false;  // the six-voice test restarts below with the new sound
    }
    if (gPanic.exchange(false, std::memory_order_relaxed)) {
      gSynth.panic();
      holding = false;
      gHoldSixVoices.store(false, std::memory_order_relaxed);
    }
    updateSixVoiceTest(gHoldSixVoices.load(std::memory_order_relaxed), holding);

    gInput.advance(kBlockMs);

    const uint32_t start = esp_cpu_get_cycle_count();
    if (gToneOn.load(std::memory_order_relaxed)) {
      // A pure 440Hz sine, the easiest thing to judge for distortion and dropouts.
      for (int16_t& sample : block) {
        sample = static_cast<int16_t>(synth::sineLookup(tonePhase) * 10000.0f);
        tonePhase += 440.0f / static_cast<float>(platform::AudioOut::kSampleRate);
        if (tonePhase >= 1.0f) tonePhase -= 1.0f;
      }
    } else {
      gSynth.renderBlock(block);
    }
    const uint32_t cycles = esp_cpu_get_cycle_count() - start;

    gAudio.write(block);
    // I2S starts before the first block exists, so its empty start-up isn't a dropout.
    if (blocksWritten < platform::AudioOut::kDmaBlocks + 1 &&
        ++blocksWritten == platform::AudioOut::kDmaBlocks + 1) {
      gAudio.resetUnderruns();
    }

    if (cycles > peak) peak = cycles;
    total += cycles;
    if (++blocks == 500) {  // publishes about once a second
      gPeakCycles.store(peak, std::memory_order_relaxed);
      gAverageCycles.store(static_cast<uint32_t>(total / blocks), std::memory_order_relaxed);
      gActiveVoices.store(gSynth.activeVoices(), std::memory_order_relaxed);
      peak = 0;
      total = 0;
      blocks = 0;
    }
  }
}

void setUpDemoPattern() {
  gProject.bpmHundredths = 12000;
  gProject.lengths[0][0] = 16;
  const uint8_t chords[4][3] = {{52, 59, 67}, {48, 55, 64}, {55, 62, 71}, {50, 57, 66}};
  for (uint8_t c = 0; c < 4; ++c) {
    const uint8_t step = static_cast<uint8_t>(c * 4);
    for (uint8_t note : chords[c]) gProject.toggleNote(0, 0, step, note);
    gProject.steps.find(0, 0, step)->gate = 90;
  }
  gProject.tracks[0].mods[0].source = seq::ModSource::Lfo;
  gProject.tracks[0].mods[0].cc = 74;
}

// Timing runs here rather than from a hardware timer so that all sequencer calls
// stay on one task. The accumulator keeps long-term tempo exact whatever the jitter.
void sequencerTask(void*) {
  setUpDemoPattern();
  int64_t last = esp_timer_get_time();
  for (;;) {
    vTaskDelay(1);
    const int64_t now = esp_timer_get_time();
    midi::Event e;
    while (gUsbToSeq.pop(e)) gSequencer.handleMidi(e);
    if (gSeqToggle.exchange(false, std::memory_order_relaxed)) {
      if (gSequencer.playing()) {
        gSequencer.stop();
      } else {
        gSequencer.start();
      }
    }
    gSequencer.advanceMicros(static_cast<uint32_t>(now - last));
    last = now;
  }
}

// Fn plus a key runs a test. Keys alone play notes, in a piano layout.
constexpr char kPianoKeys[] = "awsedftgyhujkolp;";

int noteForKey(char key) {
  for (int i = 0; kPianoKeys[i] != '\0'; ++i) {
    if (kPianoKeys[i] == key) return 60 + i;
  }
  return -1;
}

void sendTestNote() {
  usbSend(midi::Event::noteOn(0, 60, 100));
  platform::dinMidiSend(midi::Event::noteOn(0, 60, 100));
  vTaskDelay(pdMS_TO_TICKS(150));
  usbSend(midi::Event::noteOff(0, 60));
  platform::dinMidiSend(midi::Event::noteOff(0, 60));
}

void switchUsbMode() {
  gUsbModeMagic = kUsbModeMagic;
  gUsbHostNext = gHostMode ? 0 : 1;
  gDisplay.setCursor(0, 0);
  gDisplay.fillScreen(TFT_DARKGREEN);
  gDisplay.println(gHostMode ? "Restarting as USB device" : "Restarting as USB host");
  vTaskDelay(pdMS_TO_TICKS(200));
  platform::usbHandBackToSerialJtag();  // so the computer sees the device leave
  esp_restart();
}

void rebootToDownloadMode() {
  gDisplay.setCursor(0, 0);
  gDisplay.fillScreen(TFT_BLUE);
  gDisplay.println("Download mode. Flash now.");
  vTaskDelay(pdMS_TO_TICKS(200));
#ifndef BRINGUP_SKIP_USB
  platform::usbHandBackToSerialJtag();
#endif
  REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
  esp_restart();
}

char gSdStatus[32] = "SD: Fn+c to test";
char gLastKey[24] = "-";
TaskHandle_t gAudioTask = nullptr;
TaskHandle_t gSequencerTask = nullptr;

// Kept across a reset, so after a crash the next boot can say how far it got.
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
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software";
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
uint8_t gVolume = 0xBF;

void handleCommand(char key) {
  switch (key) {
    case 't':
      gToneOn.store(!gToneOn.load());
      break;
    case 'p':
      gPresetRequest.store((gPresetRequest.load() + 1) % synth::kFactoryPresets);
      break;
    case 'v':
      gHoldSixVoices.store(!gHoldSixVoices.load());
      break;
    case 'x':
      gPanic.store(true);
      break;
    case 'q':
      gSeqToggle.store(true);
      break;
    case 'm':
      sendTestNote();
      break;
    case 'c':
      platform::sdSelfTest(gSdStatus, sizeof(gSdStatus));
      break;
    case 'b':
      rebootToDownloadMode();
      break;
    case 'h':
      switchUsbMode();
      break;
    case '[':
      gVolume = gVolume >= 0x08 ? static_cast<uint8_t>(gVolume - 8) : 0;
      gAudio.setVolumeRegister(gVolume);
      break;
    case ']':
      gVolume = gVolume <= 0xF7 ? static_cast<uint8_t>(gVolume + 8) : 0xFF;
      gAudio.setVolumeRegister(gVolume);
      break;
    default:
      break;
  }
}

void drawStatus() {
  const uint32_t peak = gPeakCycles.load(std::memory_order_relaxed);
  const uint32_t average = gAverageCycles.load(std::memory_order_relaxed);
  const uint32_t last = gLastUsbEvent.load(std::memory_order_relaxed);
  char line[48];
  gDisplay.setCursor(0, 0);
  const auto print = [&](const char* text) {
    gDisplay.printf("%-39.39s\n", text);
  };

  platform::UsbHostStatus host;
  if (gHostMode) {
    host = platform::usbMidiHostStatus();
    std::snprintf(line, sizeof(line), "BRINGUP USB HOST %s %s",
                  host.midi ? "MIDI" : (host.attached ? "not MIDI" : "--"), gToneOn.load() ? "TONE" : "");
  } else {
    std::snprintf(line, sizeof(line), "BRINGUP USB:%s %s", platform::usbMidiMounted() ? "up" : "--",
                  gToneOn.load() ? "TONE" : "");
  }
  print(line);
  if (gHostMode) {
    if (host.attached) {
      std::snprintf(line, sizeof(line), "Dev %04X:%04X %s", host.vid, host.pid, host.product);
    } else {
      std::snprintf(line, sizeof(line), "Dev none: needs 5V from outside");
    }
    print(line);
    std::snprintf(line, sizeof(line), "Host in %lu out %lu err %lu",
                  static_cast<unsigned long>(host.packetsIn),
                  static_cast<unsigned long>(host.packetsOut),
                  static_cast<unsigned long>(host.errors));
    print(line);
    if (gEightMuSeen.load(std::memory_order_relaxed)) {
      const uint32_t version = gEightMuVersion.load(std::memory_order_relaxed);
      const unsigned major = (version >> 16) & 0xFF;
      const unsigned minor = (version >> 8) & 0xFF;
      const unsigned point = version & 0xFF;
      const bool v1 = gEightMuV1.load(std::memory_order_relaxed);
      if (v1 && (major < 1 || (major == 1 && minor < 5))) {
        std::snprintf(line, sizeof(line), "8mu v1 %u.%u.%u: need firmware 1.5+", major, minor,
                      point);
      } else {
        std::snprintf(line, sizeof(line), "8mu %s %u.%u.%u bank %u cfg %luB", v1 ? "v1" : "v2",
                      major, minor, point,
                      static_cast<unsigned>(gEightMuBank.load(std::memory_order_relaxed)) + 1,
                      static_cast<unsigned long>(gEightMuLength.load(std::memory_order_relaxed)));
      }
    } else {
      std::snprintf(line, sizeof(line), "8mu waiting: req %lu sysex %lu",
                    static_cast<unsigned long>(gConfigRequests.load(std::memory_order_relaxed)),
                    static_cast<unsigned long>(gSysexMessages.load(std::memory_order_relaxed)));
    }
    print(line);
  }
  std::snprintf(line, sizeof(line), "Preset %d %s", gPresetRequest.load(),
                synth::factoryPreset(gPresetRequest.load()).name);
  print(line);
  std::snprintf(line, sizeof(line), "CPU avg %lu%% peak %lu%% voices %d",
                static_cast<unsigned long>(average * 100 / kCyclesPerBlock),
                static_cast<unsigned long>(peak * 100 / kCyclesPerBlock),
                gActiveVoices.load(std::memory_order_relaxed));
  print(line);
  std::snprintf(line, sizeof(line), "Underruns %lu  Vol 0x%02X",
                static_cast<unsigned long>(gAudio.underruns()), gVolume);
  print(line);
  std::snprintf(line, sizeof(line), "USB in %lu last %06lX  DIN in %lu",
                static_cast<unsigned long>(gUsbEvents.load()),
                static_cast<unsigned long>(last),
                static_cast<unsigned long>(gDinEvents.load()));
  print(line);
  std::snprintf(line, sizeof(line), "Seq %s step %d  Key %s",
                gSequencer.playing() ? "play" : "stop", gSequencer.stepPosition(0), gLastKey);
  print(line);
  print(gSdStatus);
  // The axes: lying flat is z +1, right edge down raises X, top edge down raises Y.
  const app::MotionStatus motion = app::motionStatus();
  if (motion.present) {
    std::snprintf(line, sizeof(line), "IMU %+.2f %+.2f %+.2f X%+d Y%+d s%lu",
                  static_cast<double>(motion.ax), static_cast<double>(motion.ay),
                  static_cast<double>(motion.az), static_cast<int>(motion.rollDegrees),
                  static_cast<int>(motion.pitchDegrees), static_cast<unsigned long>(motion.shakes));
  } else {
    std::snprintf(line, sizeof(line), "IMU none");
  }
  print(line);
  // The least free stack each task has had, in bytes. Near zero means it's about to overflow.
  std::snprintf(line, sizeof(line), "Stack free audio %u seq %u",
                gAudioTask ? static_cast<unsigned>(uxTaskGetStackHighWaterMark(gAudioTask)) : 0u,
                gSequencerTask ? static_cast<unsigned>(uxTaskGetStackHighWaterMark(gSequencerTask))
                               : 0u);
  print(line);
  print("Keys play notes. Fn +");
  print("t tone  p preset  v 6voices  x panic");
  print("q seq  m MIDI out  c SD  [ ] vol");
  print(gHostMode ? "b flash mode  h USB device mode" : "b flash mode  h USB host mode");
  static int drawCount = 0;
  if (++drawCount % 4 != 0) return;
  ESP_LOGI(kTag,
           "preset=%d voices=%d cpu avg=%lu%% peak=%lu%% underruns=%lu heap=%lu stack audio=%u "
           "seq=%u",
           gPresetRequest.load(), gActiveVoices.load(std::memory_order_relaxed),
           static_cast<unsigned long>(average * 100 / kCyclesPerBlock),
           static_cast<unsigned long>(peak * 100 / kCyclesPerBlock),
           static_cast<unsigned long>(gAudio.underruns()),
           static_cast<unsigned long>(esp_get_free_heap_size()),
           gAudioTask ? static_cast<unsigned>(uxTaskGetStackHighWaterMark(gAudioTask)) : 0u,
           gSequencerTask ? static_cast<unsigned>(uxTaskGetStackHighWaterMark(gSequencerTask))
                          : 0u);
}

}  // namespace

extern "C" void app_main(void) {
  synth::initDspTables();

  gDisplay.init();
  gDisplay.setBrightness(128);
  gDisplay.fillScreen(TFT_BLACK);
  gDisplay.setTextColor(TFT_WHITE, TFT_BLACK);
  gDisplay.setFont(&fonts::Font0);
  gDisplay.setTextSize(1);
  gDisplay.println("Starting...");

  const esp_reset_reason_t reason = esp_reset_reason();
  if (reason != ESP_RST_POWERON && reason != ESP_RST_SW) {
    const bool known = gStageMagic == kStageMagic;
    gStage[sizeof(gStage) - 1] = '\0';
    ESP_LOGE(kTag, "Restarted by %s, last stage %s", resetReasonName(reason),
             known ? gStage : "unknown");
    gDisplay.printf("Restarted by %s\nLast stage: %s\n", resetReasonName(reason),
                    known ? gStage : "unknown");
    vTaskDelay(pdMS_TO_TICKS(4000));
  }

  // A failed driver is reported on screen instead of aborting, so the rest of the
  // board can still be checked.
  const auto report = [](const char* name, esp_err_t err) {
    if (err == ESP_OK) return;
    ESP_LOGE(kTag, "%s failed: %s", name, esp_err_to_name(err));
    gDisplay.printf("%s FAILED: %s\n", name, esp_err_to_name(err));
    vTaskDelay(pdMS_TO_TICKS(1500));
  };

  gHostMode = gUsbModeMagic == kUsbModeMagic && gUsbHostNext == 1;
#ifdef BRINGUP_SKIP_USB
  // Diagnostic builds leave USB to the chip's own serial port, which carries crash reports.
  gHostMode = false;
  gDisplay.println("USB MIDI skipped");
#else
  if (gHostMode) {
    setStage("usb host");
    platform::usbMidiHostSetSysexHandler(onUsbSysex, nullptr);
    report("USB host", platform::usbMidiHostBegin(onUsbMidi, nullptr));
  } else {
    setStage("usb");
    report("USB", platform::usbMidiBegin(onUsbMidi, nullptr));
  }
#endif
  setStage("audio");
  report("Audio", gAudio.begin());
  setStage("keyboard");
  platform::Keyboard keyboard;
  report("Keyboard", keyboard.begin());
  setStage("din");
  report("DIN", platform::dinMidiBegin(onDinMidi, nullptr));
  setStage("motion");
  if (!app::motionBegin()) gDisplay.println("IMU not found");

  setStage("tasks");
  xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 20, &gAudioTask, 1);
  xTaskCreatePinnedToCore(sequencerTask, "sequencer", 4096, nullptr, 15, &gSequencerTask, 0);

  setStage("running");
  gDisplay.fillScreen(TFT_BLACK);
  uint32_t lastDraw = 0;
  platform::KeyEvent event;
  for (;;) {
    while (keyboard.poll(event)) {
      if (event.pressed) {
        std::snprintf(gLastKey, sizeof(gLastKey), "%d,%d", event.row, event.col);
      }
      if (event.pressed && event.fnHeld) {
        handleCommand(event.key);
        continue;
      }
      // Releases always go through, in case Fn went down while a note was held.
      const int note = noteForKey(event.key);
      if (note >= 0) {
        const auto n = static_cast<uint8_t>(note);
        gKeysToAudio.push(event.pressed ? midi::Event::noteOn(15, n, 100)
                                        : midi::Event::noteOff(15, n));
      }
    }
    const uint32_t now = static_cast<uint32_t>(esp_timer_get_time() / 1000);
    if (gHostMode) {
      const platform::UsbHostStatus host = platform::usbMidiHostStatus();
      if (!host.midi) {
        // A new device gets a fresh look, and a request straight away.
        gEightMuSeen.store(false, std::memory_order_relaxed);
        gEightMuLastRequestMs.store(0, std::memory_order_relaxed);
      } else if (!gEightMuSeen.load(std::memory_order_relaxed)) {
        const uint32_t last = gEightMuLastRequestMs.load(std::memory_order_relaxed);
        if (last == 0 || now - last >= 1000) {
          gEightMuLastRequestMs.store(now, std::memory_order_relaxed);
          requestEightMuConfig();
        }
      }
    }
    if (now - lastDraw >= 250) {
      lastDraw = now;
      drawStatus();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
