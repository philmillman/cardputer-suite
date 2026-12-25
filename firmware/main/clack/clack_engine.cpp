#include "clack_engine.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "../app/storage.h"
#include "clack/engine.h"
#include "clack/samples.h"
#include "clack_bench.h"
#include "clack_samples.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi/spsc_queue.h"
#include "motion/motion.h"
#include "platform/usb_midi.h"

namespace clack_fw {
namespace {

constexpr const char* kTag = "engine";
constexpr uint32_t kCpuHz = 240000000;
constexpr uint32_t kCyclesPerBlock =
    kCpuHz / platform::AudioOut::kSampleRate * platform::AudioOut::kBlockFrames;
static_assert(clack::kBlockFrames == platform::AudioOut::kBlockFrames, "one block size");
static_assert(clack::kSampleRate == platform::AudioOut::kSampleRate, "one rate");

// What's rendered now is heard once the DMA has played what's ahead of it.
constexpr int kOutputFrames = platform::AudioOut::kDmaBlocks * platform::AudioOut::kBlockFrames;
// Anything noticed later than this was held up while the audio stood still.
constexpr int kMostLateFrames = clack::kSampleRate / 10;

struct TimedMidi {
  midi::Event event;
  uint32_t micros;
};

// Each queue has one task at either end.
midi::SpscQueue<clack::Command, 64> gKeysToAudio;
midi::SpscQueue<clack::Command, 32> gUiToAudio;
midi::SpscQueue<TimedMidi, 128> gUsbToAudio;
midi::SpscQueue<clack::KeyEvent, 32> gKeysToUi;

platform::AudioOut gAudio;
clack::SampleBank gBank;
clack::Params gParams;
clack::Engine gEngine;
clack::Looper gLooper(gBank, gEngine, gParams);
clack::KeyPlayer gPlayer;
platform::Keyboard* gKeyboard = nullptr;

// The UI asks the audio task to leave the looper alone before it saves or loads.
std::atomic<bool> gPauseRequest{false};
std::atomic<bool> gPaused{false};

TaskHandle_t gAudioTask = nullptr;
std::atomic<uint32_t> gUsbEvents{0};
std::atomic<uint32_t> gPeakCycles{0};
std::atomic<uint32_t> gAverageCycles{0};
std::atomic<int> gActiveVoices{0};
std::atomic<uint32_t> gKeyMicros{0};

uint32_t nowMicros() { return static_cast<uint32_t>(esp_timer_get_time()); }

// How many frames before the block about to be made the player heard this happen.
int lateness(uint32_t micros) {
  const uint32_t ago = nowMicros() - micros;
  // A time from another task can be a moment ahead.
  if (ago > 0x80000000u) return kOutputFrames;
  const uint32_t frames = ago / 1000u >= 1000u ? kMostLateFrames : ago * 32u / 1000u;
  return kOutputFrames + std::min(static_cast<int>(frames), kMostLateFrames);
}

// ---- The audio task ----

void audioTask(void*) {
#ifdef CLACK_BENCH
  benchEngine(gBank, gEngine, gLooper, gParams);
#endif
  int16_t block[clack::kBlockFrames] = {};
  uint32_t peak = 0;
  uint64_t total = 0;
  uint32_t blocks = 0;
  int started = 0;
  for (;;) {
    if (gPauseRequest.load(std::memory_order_acquire)) {
      if (!gPaused.load()) {
        // One block to fade in, so stopping doesn't click.
        gEngine.fadeAll();
        gEngine.render(block);
        gAudio.write(block);
        gEngine.clear();
        gPaused.store(true, std::memory_order_release);
      }
      std::memset(block, 0, sizeof(block));
      gAudio.write(block);
      continue;
    }
    gPaused.store(false, std::memory_order_relaxed);

    const motion::Snapshot motion = motion::current();
    const uint32_t start = esp_cpu_get_cycle_count();
    gLooper.setMotion(motion.tiltX, motion.shakes);
    clack::Command c;
    while (gKeysToAudio.pop(c)) {
      const uint32_t waited = nowMicros() - c.micros;
      if (waited < 1000000u && waited > gKeyMicros.load(std::memory_order_relaxed)) {
        gKeyMicros.store(waited, std::memory_order_relaxed);
      }
      gLooper.command(c, lateness(c.micros));
    }
    while (gUiToAudio.pop(c)) gLooper.command(c, lateness(c.micros));
    TimedMidi m;
    while (gUsbToAudio.pop(m)) gLooper.midi(m.event, lateness(m.micros));
    gLooper.process();
    gEngine.render(block);
    const uint32_t cycles = esp_cpu_get_cycle_count() - start;

    gAudio.write(block);
    // I2S starts before the first block exists, so its empty start-up isn't a dropout.
    if (started <= platform::AudioOut::kDmaBlocks &&
        ++started == platform::AudioOut::kDmaBlocks + 1) {
      gAudio.resetUnderruns();
    }
    if (cycles > peak) peak = cycles;
    total += cycles;
    if (++blocks == 500) {  // about once a second
      gPeakCycles.store(peak, std::memory_order_relaxed);
      gAverageCycles.store(static_cast<uint32_t>(total / blocks), std::memory_order_relaxed);
      gActiveVoices.store(gEngine.activeVoices(), std::memory_order_relaxed);
      peak = 0;
      total = 0;
      blocks = 0;
    }
  }
}

// ---- The key task ----

// Reads the keys far more often than the screen draws, and sends the MIDI the looper makes.
void keyTask(void*) {
  bool ctrl = false;
  bool opt = false;
  bool alt = false;
  platform::KeyEvent raw;
  for (;;) {
    while (gKeyboard->poll(raw)) {
      clack::KeyEvent e;
      e.key = raw.key;
      e.pressed = raw.pressed;
      e.fn = raw.fnHeld;
      e.shift = raw.shiftHeld;
      if (raw.key == platform::kKeyCtrl) ctrl = raw.pressed;
      if (raw.key == platform::kKeyOpt) opt = raw.pressed;
      if (raw.key == platform::kKeyAlt) alt = raw.pressed;
      e.ctrl = ctrl;
      e.opt = opt;
      e.alt = alt;
      e.micros = nowMicros();
      clack::Command c;
      if (gPlayer.key(e, c)) {
        gKeysToAudio.push(c);
      } else {
        gKeysToUi.push(e);
      }
    }
    midi::Event out;
    while (gLooper.takeMidi(out)) platform::usbMidiSend(out);
    vTaskDelay(1);
  }
}

// ---- What the songs and screens see ----

class FirmwareBoard : public clack::Board {
 public:
  void send(const clack::Command& c) override {
    clack::Command timed = c;
    timed.micros = nowMicros();
    gUiToAudio.push(timed);
  }
  void pause() override {
    gPauseRequest.store(true);
    if (!gAudioTask) return;
    while (!gPaused.load(std::memory_order_acquire)) vTaskDelay(1);
  }
  void resume() override {
    gPauseRequest.store(false);
    if (!gAudioTask) return;
    // So a pause straight after this one is waited for too.
    while (gPaused.load(std::memory_order_acquire)) vTaskDelay(1);
    // Flash writes held the audio task up, so the DMA ran dry; that isn't a dropout anyone
    // heard, since the output was silent on purpose.
    gAudio.resetUnderruns();
  }
  float takePeak(int loop) override { return gEngine.takePeak(loop); }
  int readFile(const char* name, uint8_t* out, int capacity) override {
    return out ? app::loadFile(name, out, capacity) : app::dataFileSize(name);
  }
  bool writeFile(const char* name, const uint8_t* data, int size) override {
    return app::saveFile(name, data, size) == ESP_OK;
  }
  bool removeFile(const char* name) override { return app::removeFile(name) == ESP_OK; }
};
FirmwareBoard gBoard;

}  // namespace

platform::AudioOut& audio() { return gAudio; }

void onUsbMidi(const midi::Event& e, void*) {
  gUsbEvents.fetch_add(1, std::memory_order_relaxed);
  gUsbToAudio.push({e, nowMicros()});
}

esp_err_t soundBegin() {
  gEngine.prepare();
  const uint32_t size = static_cast<uint32_t>(clack_samples_end - clack_samples_start);
  if (!gBank.attach(clack_samples_start, size)) return ESP_ERR_INVALID_CRC;
  ESP_LOGI(kTag, "%d sounds, %lu KB", gBank.count(), static_cast<unsigned long>(size / 1024));
  return ESP_OK;
}

esp_err_t audioStart() {
  if (xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 20, &gAudioTask, 1) != pdPASS) {
    gAudioTask = nullptr;
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

esp_err_t keysStart(platform::Keyboard& keyboard) {
  gKeyboard = &keyboard;
  // Above everything else on this core, so a key is never kept waiting; it's nearly always asleep.
  if (xTaskCreatePinnedToCore(keyTask, "keys", 4096, nullptr, 14, nullptr, 0) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

bool nextKey(clack::KeyEvent& event) { return gKeysToUi.pop(event); }

clack::Params& params() { return gParams; }
clack::Looper& looper() { return gLooper; }
clack::KeyPlayer& player() { return gPlayer; }
clack::Board& board() { return gBoard; }

EngineStats engineStats() {
  EngineStats s;
  s.audioRunning = gAudioTask != nullptr;
  s.cpuAverage = static_cast<int>(gAverageCycles.load(std::memory_order_relaxed) * 100 /
                                  kCyclesPerBlock);
  s.cpuPeak =
      static_cast<int>(gPeakCycles.load(std::memory_order_relaxed) * 100 / kCyclesPerBlock);
  s.voices = gActiveVoices.load(std::memory_order_relaxed);
  s.usbEvents = gUsbEvents.load(std::memory_order_relaxed);
  s.keyMicros = gKeyMicros.load(std::memory_order_relaxed);
  s.stackAudio = gAudioTask ? static_cast<int>(uxTaskGetStackHighWaterMark(gAudioTask)) : -1;
  return s;
}

}  // namespace clack_fw
