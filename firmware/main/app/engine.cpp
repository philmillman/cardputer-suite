#include "engine.h"

#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>

#include "esp_cpu.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "midi/spsc_queue.h"
#include "motion_task.h"
#include "motion/motion.h"
#include "platform/din_midi.h"
#include "platform/sd_card.h"
#include "platform/usb_midi.h"
#include "platform/usb_midi_host.h"
#include "seq/sequencer.h"
#include "synth/guitar_input.h"
#include "synth/macros.h"
#include "synth/params.h"
#include "synth/sting.h"
#include "synth/synth.h"
#include "storage.h"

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
EventQueue gDinToSeq;
EventQueue gSeqToAudio;
EventQueue gKeysToAudio;
EventQueue gUsbToUi;
EventQueue gDinToUi;

// The UI's latest sound and guitar setup, handed to the audio task. Only the newest
// matters, so a spinlock-guarded slot does instead of a queue that could drop the last one.
portMUX_TYPE gHandoffLock = portMUX_INITIALIZER_UNLOCKED;
struct SoundHandoff {
  bool pending = false;
  bool fresh = false;
  synth::Preset preset;  // before the macros
  synth::Macros macros;
};
SoundHandoff gSoundHandoff;
SoundHandoff gSoundTaken;  // audio task only; a preset is too big for its stack
bool gGuitarPending = false;
synth::GuitarConfig gGuitarHandoff;
// Sequencer mode's sounds, one part per channel a synth track uses.
bool gSynthPending = false;
ui::SynthSetup gSynthHandoff;
int gAppliedFxPreset = -1;  // audio task only
synth::FxSettings gAppliedFx;  // audio task only
ui::SynthSetup gSynthTaken;    // audio task only; too big for its stack
synth::Preset gScratchPreset;  // too big for the audio task's stack

// What the audio task last saw, for the string meters and the monitor.
constexpr uint8_t kKeysChannel = 15;
std::atomic<uint32_t> gStringState[synth::kVoices];
portMUX_TYPE gMonitorLock = portMUX_INITIALIZER_UNLOCKED;
synth::InputMonitor gMonitorCopy;

platform::AudioOut gAudio;
// The synth is about 130KB, mostly effect buffers, so it only exists in modes that make
// sound. engineReserve() creates it, and only the audio task uses it.
struct SoundEngine {
  synth::Synth synth;
  synth::GuitarInput input{synth};
};
SoundEngine* gSound = nullptr;

bool gHostMode = false;
bool gSeqRunning = false;  // the sequencer task runs, in Sequencer or LFO mode
bool gLfoRunning = false;

bool channelInternal(uint8_t channel);
bool lfoShouldSend(const midi::Event& e);

// The sequencer's output. Channels a track routes to the internal synth go there, and
// everything else, clock included, goes out of USB and DIN. It's only ever called with the
// sequencer lock held, so the synth queue never has two writers at once.
class RoutedSink : public midi::Sink {
 public:
  void send(const midi::Event& e) override {
    if (gLfoRunning) {
      // LFO mode only drives external gear.
      if (!lfoShouldSend(e)) return;
      usbSend(e);
      platform::dinMidiSend(e);
      return;
    }
    if (!e.isRealtime() && channelInternal(e.channel())) {
      gSeqToAudio.push(e);
      return;
    }
    usbSend(e);
    platform::dinMidiSend(e);
  }
};
RoutedSink gSeqSink;
seq::Project gProject;
seq::Sequencer gSequencer(gProject, gSeqSink);
SemaphoreHandle_t gSeqLock = nullptr;

std::atomic<bool> gPanic{false};
std::atomic<bool> gSeqPanic{false};
std::atomic<uint32_t> gUsbEvents{0};
std::atomic<uint32_t> gDinEvents{0};
std::atomic<uint32_t> gPeakCycles{0};
std::atomic<uint32_t> gAverageCycles{0};
std::atomic<int> gActiveVoices{0};

TaskHandle_t gAudioTask = nullptr;
std::atomic<bool> gStingPlaying{false};
uint32_t gStingStartMs = 0;
TaskHandle_t gSequencerTask = nullptr;

void applyHandoffs() {
  SoundHandoff& sound = gSoundTaken;
  bool guitarPending = false;
  synth::GuitarConfig guitar;
  bool synthPending = false;
  ui::SynthSetup& setup = gSynthTaken;
  taskENTER_CRITICAL(&gHandoffLock);
  sound.pending = gSoundHandoff.pending;
  sound.fresh = gSoundHandoff.fresh;
  // Copying the preset only when there's a new one keeps the critical section short.
  if (sound.pending) {
    sound.preset = gSoundHandoff.preset;
    sound.macros = gSoundHandoff.macros;
  }
  gSoundHandoff.pending = false;
  gSoundHandoff.fresh = false;
  guitarPending = gGuitarPending;
  guitar = gGuitarHandoff;
  gGuitarPending = false;
  synthPending = gSynthPending;
  if (synthPending) setup = gSynthHandoff;
  gSynthPending = false;
  taskEXIT_CRITICAL(&gHandoffLock);

  if (sound.pending) {
    synth::applyMacros(sound.preset, sound.macros, gScratchPreset);
    if (sound.fresh) {
      gSound->synth.setPreset(gScratchPreset);
    } else {
      gSound->synth.updatePreset(gScratchPreset);
    }
  }
  if (guitarPending) gSound->input.configure(guitar);
  if (synthPending) {
    // Only a change of effects reloads them, so effect tails survive sound edits.
    if (setup.fxPreset != gAppliedFxPreset || !synth::sameFx(setup.fx, gAppliedFx)) {
      gScratchPreset = synth::factoryPreset(setup.fxPreset);
      gScratchPreset.fx = setup.fx;
      gSound->synth.setPreset(gScratchPreset);
      gAppliedFxPreset = setup.fxPreset;
      gAppliedFx = setup.fx;
    }
    for (int ch = 0; ch < 16; ++ch) {
      const ui::SynthSetup::Part& part = setup.parts[ch];
      if (!part.used) {
        gSound->synth.clearPart(static_cast<uint8_t>(ch));
        continue;
      }
      synth::Patch patch = part.patch;
      patch.gain *= static_cast<float>(part.level) / 100.0f;
      gSound->synth.setPart(static_cast<uint8_t>(ch), patch, part.mod, part.voices);
    }
  }
}

void publishState() {
  for (int i = 0; i < synth::kVoices; ++i) {
    const synth::Voice& v = gSound->synth.voice(i);
    const int level = static_cast<int>(v.level() * 255.0f);
    const int bend = static_cast<int>((v.pitchSemis() - static_cast<float>(v.note())) * 16.0f);
    const uint32_t packed = (v.active() ? 1u << 24 : 0u) | (v.gateOn() ? 1u << 25 : 0u) |
                            (static_cast<uint32_t>(static_cast<uint8_t>(
                                 std::clamp(bend, -127, 127)))
                             << 16) |
                            (static_cast<uint32_t>(std::clamp(level, 0, 255)) << 8) | v.note();
    gStringState[i].store(packed, std::memory_order_relaxed);
  }
  taskENTER_CRITICAL(&gMonitorLock);
  gMonitorCopy = gSound->input.monitor();
  gMonitorCopy.monoDetected = gSound->input.monoActive();
  taskEXIT_CRITICAL(&gMonitorLock);
}

// ---- Files in a folder on the SD card, by name: <folder>/<name><ext>.

// The names in name order, up to `max`, each at most `nameMax` characters (longer ones are
// skipped). -1 when there's no card.
template <typename Name>
int listSdFolder(const char* folder, const char* ext, Name* out, int max) {
  if (!platform::sdMounted()) return -1;
  DIR* dir = opendir(folder);
  if (!dir) return 0;  // nothing saved yet
  const size_t extLen = std::strlen(ext);
  const size_t nameMax = sizeof(out->text) - 1;
  int count = 0;
  while (dirent* entry = readdir(dir)) {
    const char* name = entry->d_name;
    const size_t len = std::strlen(name);
    // Skips macOS's "._" files, which a card written from a Mac is full of.
    if (name[0] == '.' || len <= extLen || len - extLen > nameMax) continue;
    if (strcasecmp(name + len - extLen, ext) != 0) continue;
    if (count == max) break;
    if (out) std::snprintf(out[count].text, sizeof(out[count].text), "%.*s",
                           static_cast<int>(len - extLen), name);
    ++count;
  }
  closedir(dir);
  if (out) {
    std::sort(out, out + count,
              [](const Name& a, const Name& b) { return strcasecmp(a.text, b.text) < 0; });
  }
  return count;
}

const char* sdFilePath(const char* folder, const char* name, const char* ext, char* out,
                       size_t size) {
  std::snprintf(out, size, "%s/%s%s", folder, name, ext);
  return out;
}

int sdFileSize(const char* folder, const char* name, const char* ext) {
  char path[80];
  struct stat st;
  if (!platform::sdMounted() || stat(sdFilePath(folder, name, ext, path, sizeof(path)), &st) != 0) {
    return -1;
  }
  return static_cast<int>(st.st_size);
}

bool writeSdFile(const char* folder, const char* name, const char* ext, const void* data,
                 int size) {
  if (!platform::sdMounted()) return false;
  mkdir("/sd/baymud", 0775);
  mkdir(folder, 0775);
  // Written beside it first, so a card pulled halfway never leaves half a file under the
  // real name.
  char path[80];
  char temp[84];
  sdFilePath(folder, name, ext, path, sizeof(path));
  std::snprintf(temp, sizeof(temp), "%s/~saving.tmp", folder);
  FILE* f = std::fopen(temp, "wb");
  if (!f) return false;
  const bool ok = std::fwrite(data, 1, static_cast<size_t>(size), f) == static_cast<size_t>(size);
  if (std::fclose(f) != 0 || !ok) {
    std::remove(temp);
    return false;
  }
  std::remove(path);  // FAT won't rename over a file
  return std::rename(temp, path) == 0;
}

int readSdFile(const char* folder, const char* name, const char* ext, void* out, int capacity) {
  char path[80];
  if (!platform::sdMounted()) return -1;
  FILE* f = std::fopen(sdFilePath(folder, name, ext, path, sizeof(path)), "rb");
  if (!f) return -1;
  const int n = static_cast<int>(std::fread(out, 1, static_cast<size_t>(capacity), f));
  std::fclose(f);
  return n;
}

class FirmwareSynth : public ui::SynthBackend {
 public:
  void loadSound(const synth::Preset& preset, const synth::Macros& macros,
                 bool fresh) override {
    taskENTER_CRITICAL(&gHandoffLock);
    gSoundHandoff.pending = true;
    // A fresh load followed by an edit before the audio task looks is still fresh.
    gSoundHandoff.fresh = gSoundHandoff.fresh || fresh;
    gSoundHandoff.preset = preset;
    gSoundHandoff.macros = macros;
    taskEXIT_CRITICAL(&gHandoffLock);
  }
  void configureGuitar(const synth::GuitarConfig& config) override {
    taskENTER_CRITICAL(&gHandoffLock);
    gGuitarPending = true;
    gGuitarHandoff = config;
    taskEXIT_CRITICAL(&gHandoffLock);
  }
  void playNote(uint8_t note, bool on) override {
    gKeysToAudio.push(on ? midi::Event::noteOn(kKeysChannel, note, 100)
                         : midi::Event::noteOff(kKeysChannel, note));
  }
  void readStrings(ui::StringView* out) override {
    for (int i = 0; i < synth::kVoices; ++i) {
      const uint32_t p = gStringState[i].load(std::memory_order_relaxed);
      out[i].active = (p >> 24) & 1;
      out[i].gate = (p >> 25) & 1;
      out[i].note = static_cast<uint8_t>(p & 0xFF);
      out[i].level = static_cast<uint8_t>((p >> 8) & 0xFF);
      out[i].bend = static_cast<float>(static_cast<int8_t>((p >> 16) & 0xFF)) / 16.0f;
    }
  }
  void readMonitor(synth::InputMonitor& out) override {
    taskENTER_CRITICAL(&gMonitorLock);
    out = gMonitorCopy;
    taskEXIT_CRITICAL(&gMonitorLock);
  }
  Motion motion() override {
    const motion::Snapshot s = motion::current();
    Motion out;
    out.present = s.present;
    out.tiltX = s.tiltX;
    out.tiltY = s.tiltY;
    out.shake = s.shake;
    return out;
  }
  void levelMotion() override { motionLevel(); }

  // Presets on the SD card, in /sd/baymud/presets, as the web preset editor writes them.
  int listSdPresets(SdPresetName* out, int max) override {
    return listSdFolder(ui::kSdPresetsFolder, ui::kSdPresetExtension, out, max);
  }
  int sdPresetSize(const char* name) override {
    return sdFileSize(ui::kSdPresetsFolder, name, ui::kSdPresetExtension);
  }
  int readSdPreset(const char* name, char* out, int capacity) override {
    return readSdFile(ui::kSdPresetsFolder, name, ui::kSdPresetExtension, out, capacity);
  }
  bool writeSdPreset(const char* name, const char* text, int size) override {
    return writeSdFile(ui::kSdPresetsFolder, name, ui::kSdPresetExtension, text, size);
  }
};
FirmwareSynth gFirmwareSynth;

class FirmwareSeq : public ui::SeqBackend {
 public:
  // Flash files start with `prefix`; SD projects are <sdFolder>/<name><sdExtension>.
  FirmwareSeq(const char* prefix, const char* sdFolder, const char* sdExtension)
      : prefix_(prefix), sdFolder_(sdFolder), sdExtension_(sdExtension) {}
  void lock() override { xSemaphoreTakeRecursive(gSeqLock, portMAX_DELAY); }
  void unlock() override { xSemaphoreGiveRecursive(gSeqLock); }
  uint64_t nowMicros() override { return static_cast<uint64_t>(esp_timer_get_time()); }
  void setSynth(const ui::SynthSetup& setup) override {
    taskENTER_CRITICAL(&gHandoffLock);
    gSynthPending = true;
    gSynthHandoff = setup;
    taskEXIT_CRITICAL(&gHandoffLock);
    // Tracks can share the synth on several channels, so it never guesses at strings.
    synth::GuitarConfig poly;
    poly.mode = synth::PickupMode::Poly;
    poly.bendRangeSemis = 2.0f;
    gFirmwareSynth.configureGuitar(poly);
  }
  int fileSize(int slot) override {
    char name[24];
    return dataFileSize(fileName(slot, name, sizeof(name)));
  }
  bool writeFile(int slot, const uint8_t* data, int size) override {
    char name[24];
    return saveFile(fileName(slot, name, sizeof(name)), data, size) == ESP_OK;
  }
  int readFile(int slot, uint8_t* out, int capacity) override {
    char name[24];
    return loadFile(fileName(slot, name, sizeof(name)), out, capacity);
  }

  // Projects on the SD card.
  int listSdProjects(SdName* out, int max) override {
    return listSdFolder(sdFolder_, sdExtension_, out, max);
  }
  int sdProjectSize(const char* name) override {
    return sdFileSize(sdFolder_, name, sdExtension_);
  }
  bool writeSdProject(const char* name, const uint8_t* data, int size) override {
    return writeSdFile(sdFolder_, name, sdExtension_, data, size);
  }
  int readSdProject(const char* name, uint8_t* out, int capacity) override {
    return readSdFile(sdFolder_, name, sdExtension_, out, capacity);
  }

 private:
  const char* fileName(int slot, char* out, size_t size) const {
    if (slot == 0) {
      std::snprintf(out, size, "%s_working.bin", prefix_);
    } else {
      std::snprintf(out, size, "%s%d.bin", prefix_, slot);
    }
    return out;
  }
  const char* prefix_;
  const char* sdFolder_;
  const char* sdExtension_;
};
// Only one mode runs, so both share the project and sequencer, with their own files.
FirmwareSeq gFirmwareSeq("project", ui::kSdProjectsFolder, ui::kSdProjectExtension);
FirmwareSeq gFirmwareLfo("lfo", ui::kSdLfosFolder, ui::kSdLfoExtension);
ui::SeqMode gSeqMode(gProject, gSequencer, gFirmwareSeq);
ui::LfoMode gLfoMode(gProject, gSequencer, gFirmwareLfo);

bool channelInternal(uint8_t channel) { return gSeqMode.channelInternal(channel); }
bool lfoShouldSend(const midi::Event& e) { return gLfoMode.shouldSend(e); }

void stingTask(void*) {
  auto* sting = new (std::nothrow) synth::StartupSting();
  if (sting) {
    sting->prepare(platform::AudioOut::kSampleRate);
    while (static_cast<uint32_t>(esp_timer_get_time() / 1000) < gStingStartMs) {
      vTaskDelay(pdMS_TO_TICKS(5));
    }
    float block[synth::kBlockSize];
    int16_t pcm[synth::kBlockSize];
    while (sting->render(block)) {
      for (int i = 0; i < synth::kBlockSize; ++i) pcm[i] = static_cast<int16_t>(block[i] * 32767.0f);
      gAudio.write(pcm);
    }
    delete sting;
  }
  // A few silent blocks, so the DMA buffers end clean.
  int16_t silence[synth::kBlockSize] = {};
  for (int i = 0; i < platform::AudioOut::kDmaBlocks + 1; ++i) gAudio.write(silence);
  gStingPlaying.store(false);
  vTaskDelete(nullptr);
}

void audioTask(void*) {
  // The startup sound has the output until it's done.
  while (gStingPlaying.load()) vTaskDelay(pdMS_TO_TICKS(5));
  gSound->synth.prepare(platform::AudioOut::kSampleRate);
  gSound->synth.setPreset(synth::factoryPreset(0));
  gSound->input.configure(synth::GuitarConfig{});

  int16_t block[synth::kBlockSize];
  uint32_t peak = 0;
  uint64_t total = 0;
  uint32_t blocks = 0;
  uint32_t blocksWritten = 0;

  for (;;) {
    applyHandoffs();
    midi::Event e;
    while (gUsbToAudio.pop(e)) gSound->input.handle(e);
    while (gDinToAudio.pop(e)) gSound->input.handle(e);
    while (gKeysToAudio.pop(e)) gSound->input.handle(e);
    while (gSeqToAudio.pop(e)) gSound->input.handle(e);
    if (gPanic.exchange(false, std::memory_order_relaxed)) gSound->synth.panic();

    gSound->input.advance(kBlockMs);
    const motion::Snapshot motion = motion::current();
    gSound->synth.setMotion(motion.tiltX, motion.tiltY, motion.shake, motion.shakes);
    const uint32_t start = esp_cpu_get_cycle_count();
    gSound->synth.renderBlock(block);
    const uint32_t cycles = esp_cpu_get_cycle_count() - start;

    gAudio.write(block);
    // I2S starts before the first block exists, so its empty start-up isn't a dropout.
    if (blocksWritten < platform::AudioOut::kDmaBlocks + 1 &&
        ++blocksWritten == platform::AudioOut::kDmaBlocks + 1) {
      gAudio.resetUnderruns();
    }

    if ((blocks & 7) == 0) publishState();  // every 16ms
    if (cycles > peak) peak = cycles;
    total += cycles;
    if (++blocks == 500) {  // about once a second
      gPeakCycles.store(peak, std::memory_order_relaxed);
      gAverageCycles.store(static_cast<uint32_t>(total / blocks), std::memory_order_relaxed);
      gActiveVoices.store(gSound->synth.activeVoices(), std::memory_order_relaxed);
      peak = 0;
      total = 0;
      blocks = 0;
    }
  }
}

// Timing runs here rather than from a hardware timer so that all sequencer calls stay on
// one task. The accumulator keeps long-term tempo exact whatever the jitter.
void seqInput(const midi::Event& e) {
  if (gLfoRunning) {
    gLfoMode.input(e);
    return;
  }
  // Notes play through the selected track, and record into it.
  if (e.isNoteOn() || e.isNoteOff()) {
    gSeqMode.liveInput(e);
  } else {
    gSequencer.handleMidi(e);
  }
}

void sequencerTask(void*) {
  int64_t last = esp_timer_get_time();
  for (;;) {
    vTaskDelay(1);
    xSemaphoreTakeRecursive(gSeqLock, portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    midi::Event e;
    while (gUsbToSeq.pop(e)) seqInput(e);
    while (gDinToSeq.pop(e)) seqInput(e);
    if (gSeqPanic.exchange(false, std::memory_order_relaxed)) gSequencer.stop();
    const motion::Snapshot motion = motion::current();
    gSequencer.setMotion(motion.tiltX, motion.tiltY, motion.shake, motion.shakes);
    gSequencer.advanceMicros(static_cast<uint32_t>(now - last));
    last = now;
    xSemaphoreGiveRecursive(gSeqLock);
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
  // In Sequencer mode everything goes through the sequencer, which routes it.
  if (gSeqRunning) {
    gUsbToSeq.push(e);
    return;
  }
  if (e.isRealtime()) return;
  if (gAudioTask) gUsbToAudio.push(e);
  gUsbToUi.push(e);
}

void onDinMidi(const midi::Event& e, void*) {
  gDinEvents.fetch_add(1, std::memory_order_relaxed);
  if (gSeqRunning) {
    gDinToSeq.push(e);
    return;
  }
  if (e.isRealtime()) return;
  if (gAudioTask) gDinToAudio.push(e);
  gDinToUi.push(e);
}

ui::SynthBackend& synthBackend() { return gFirmwareSynth; }

ui::SeqMode& seqMode() { return gSeqMode; }

ui::LfoMode& lfoMode() { return gLfoMode; }

bool popUiMidi(midi::Event& event, ui::MidiSource& source) {
  if (gUsbToUi.pop(event)) {
    source = ui::MidiSource::Usb;
    return true;
  }
  if (gDinToUi.pop(event)) {
    source = ui::MidiSource::Din;
    return true;
  }
  return false;
}

void playStartupSound(uint32_t startAtMs) {
  gStingStartMs = startAtMs;
  gStingPlaying.store(true);
  if (xTaskCreatePinnedToCore(stingTask, "sting", 4096, nullptr, 20, nullptr, 1) != pdPASS) {
    gStingPlaying.store(false);
  }
}

esp_err_t engineReserve(ui::Mode mode) {
  if (!modeUsesAudio(mode) || gSound) return ESP_OK;
  gSound = new (std::nothrow) SoundEngine;
  return gSound ? ESP_OK : ESP_ERR_NO_MEM;
}

void engineStart(ui::Mode mode) {
  if (modeUsesAudio(mode) && gSound) {
    xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 20, &gAudioTask, 1);
  }
  if (mode == ui::Mode::Sequencer || mode == ui::Mode::Lfo) {
    gSeqLock = xSemaphoreCreateRecursiveMutex();
    gLfoRunning = mode == ui::Mode::Lfo;
    gSeqRunning = true;
    xTaskCreatePinnedToCore(sequencerTask, "sequencer", 4096, nullptr, 15, &gSequencerTask, 0);
  }
}

void engineSetFastCc(bool fast) {
  if (!gSeqLock) return;  // a mode with no sequencer
  xSemaphoreTakeRecursive(gSeqLock, portMAX_DELAY);
  gSequencer.setCcPerUpdate(fast ? 8 : 4);
  xSemaphoreGiveRecursive(gSeqLock);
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
