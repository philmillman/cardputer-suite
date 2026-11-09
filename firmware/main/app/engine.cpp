#include "engine.h"

#include <atomic>

#include "esp_cpu.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi/spsc_queue.h"
#include "platform/usb_midi.h"
#include "platform/usb_midi_host.h"
#include "seq/sequencer.h"
#include "synth/guitar_input.h"
#include "synth/synth.h"

namespace app {
namespace {

constexpr uint32_t kCpuHz = 240000000;
constexpr uint32_t kCyclesPerBlock =
    kCpuHz / platform::AudioOut::kSampleRate * platform::AudioOut::kBlockFrames;
constexpr float kBlockMs = 1000.0f * synth::kBlockSize / platform::AudioOut::kSampleRate;

using EventQueue = midi::SpscQueue<midi::Event, 128>;

// Each source gets its own queue, because a queue only allows one writer.
EventQueue gUsbToAudio;
EventQueue gDinToAudio;
EventQueue gUsbToSeq;

platform::AudioOut gAudio;
synth::Synth gSynth;
synth::GuitarInput gInput(gSynth);

bool gHostMode = false;
bool gSeqRunning = false;

class UsbSink : public midi::Sink {
 public:
  void send(const midi::Event& e) override { usbSend(e); }
};
UsbSink gUsbSink;
seq::Project gProject;
seq::Sequencer gSequencer(gProject, gUsbSink);

std::atomic<bool> gPanic{false};
std::atomic<bool> gSeqPanic{false};
std::atomic<uint32_t> gUsbEvents{0};
std::atomic<uint32_t> gDinEvents{0};
std::atomic<uint32_t> gPeakCycles{0};
std::atomic<uint32_t> gAverageCycles{0};
std::atomic<int> gActiveVoices{0};

TaskHandle_t gAudioTask = nullptr;
TaskHandle_t gSequencerTask = nullptr;

void audioTask(void*) {
  gSynth.prepare(platform::AudioOut::kSampleRate);
  gSynth.setPreset(synth::factoryPreset(0));
  gInput.configure(synth::GuitarConfig{});

  int16_t block[synth::kBlockSize];
  uint32_t peak = 0;
  uint64_t total = 0;
  uint32_t blocks = 0;
  uint32_t blocksWritten = 0;

  for (;;) {
    midi::Event e;
    while (gUsbToAudio.pop(e)) gInput.handle(e);
    while (gDinToAudio.pop(e)) gInput.handle(e);
    if (gPanic.exchange(false, std::memory_order_relaxed)) gSynth.panic();

    gInput.advance(kBlockMs);
    const uint32_t start = esp_cpu_get_cycle_count();
    gSynth.renderBlock(block);
    const uint32_t cycles = esp_cpu_get_cycle_count() - start;

    gAudio.write(block);
    // I2S starts before the first block exists, so its empty start-up isn't a dropout.
    if (blocksWritten < platform::AudioOut::kDmaBlocks + 1 &&
        ++blocksWritten == platform::AudioOut::kDmaBlocks + 1) {
      gAudio.resetUnderruns();
    }

    if (cycles > peak) peak = cycles;
    total += cycles;
    if (++blocks == 500) {  // about once a second
      gPeakCycles.store(peak, std::memory_order_relaxed);
      gAverageCycles.store(static_cast<uint32_t>(total / blocks), std::memory_order_relaxed);
      gActiveVoices.store(gSynth.activeVoices(), std::memory_order_relaxed);
      peak = 0;
      total = 0;
      blocks = 0;
    }
  }
}

// Timing runs here rather than from a hardware timer so that all sequencer calls stay on
// one task. The accumulator keeps long-term tempo exact whatever the jitter.
void sequencerTask(void*) {
  int64_t last = esp_timer_get_time();
  for (;;) {
    vTaskDelay(1);
    const int64_t now = esp_timer_get_time();
    midi::Event e;
    while (gUsbToSeq.pop(e)) gSequencer.handleMidi(e);
    if (gSeqPanic.exchange(false, std::memory_order_relaxed) && gSequencer.playing()) {
      gSequencer.stop();
    }
    gSequencer.advanceMicros(static_cast<uint32_t>(now - last));
    last = now;
  }
}

int stackFree(TaskHandle_t task) {
  return task ? static_cast<int>(uxTaskGetStackHighWaterMark(task)) : -1;
}

}  // namespace

platform::AudioOut& audio() { return gAudio; }

bool modeUsesAudio(ui::Mode mode) { return mode != ui::Mode::Lfo; }

void engineSetUsbHost(bool host) { gHostMode = host; }

bool usbSend(const midi::Event& e) {
  return gHostMode ? platform::usbMidiHostSend(e) : platform::usbMidiSend(e);
}

void onUsbMidi(const midi::Event& e, void*) {
  gUsbEvents.fetch_add(1, std::memory_order_relaxed);
  if (e.isRealtime()) {
    if (gSeqRunning) gUsbToSeq.push(e);
  } else if (gAudioTask) {
    gUsbToAudio.push(e);
  }
}

void onDinMidi(const midi::Event& e, void*) {
  gDinEvents.fetch_add(1, std::memory_order_relaxed);
  if (gAudioTask) gDinToAudio.push(e);
}

void engineStart(ui::Mode mode) {
  if (modeUsesAudio(mode)) {
    xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 20, &gAudioTask, 1);
  }
  if (mode == ui::Mode::Sequencer) {
    gSeqRunning = true;
    xTaskCreatePinnedToCore(sequencerTask, "sequencer", 4096, nullptr, 15, &gSequencerTask, 0);
  }
}

void enginePanic() {
  gPanic.store(true, std::memory_order_relaxed);
  gSeqPanic.store(true, std::memory_order_relaxed);
}

EngineStats engineStats() {
  EngineStats s;
  s.audioRunning = gAudioTask != nullptr;
  s.cpuAverage = static_cast<int>(gAverageCycles.load(std::memory_order_relaxed) * 100 /
                                  kCyclesPerBlock);
  s.cpuPeak =
      static_cast<int>(gPeakCycles.load(std::memory_order_relaxed) * 100 / kCyclesPerBlock);
  s.voices = gActiveVoices.load(std::memory_order_relaxed);
  s.usbEvents = gUsbEvents.load(std::memory_order_relaxed);
  s.dinEvents = gDinEvents.load(std::memory_order_relaxed);
  s.stackAudio = stackFree(gAudioTask);
  s.stackSequencer = stackFree(gSequencerTask);
  return s;
}

}  // namespace app
