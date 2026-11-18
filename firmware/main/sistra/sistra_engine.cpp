#include "sistra_engine.h"

#include <atomic>
#include <cstring>

#include "esp_cpu.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "midi/spsc_queue.h"
#include "sistra/engine.h"
#include "sistra/import.h"
#include "sistra/player.h"
#include "sistra/project.h"
#include "sistra/pool.h"
#include "sistra_files.h"

namespace sistra_fw {
namespace {

constexpr const char* kTag = "engine";
constexpr uint32_t kCpuHz = 240000000;
constexpr uint32_t kCyclesPerBlock =
    kCpuHz / platform::AudioOut::kSampleRate * platform::AudioOut::kBlockFrames;
static_assert(sistra::kBlockFrames == platform::AudioOut::kBlockFrames, "one block size");
static_assert(sistra::kSampleRate == platform::AudioOut::kSampleRate, "one rate");

// What the UI asks of the audio task. Everything it needs comes with it, so the audio task
// never reads the pool's directory, which the worker may be changing.
using EventQueue = midi::SpscQueue<midi::Event, 128>;
using CommandQueue = midi::SpscQueue<sistra::PlayerCommand, 32>;
EventQueue gUsbToAudio;
CommandQueue gUiToAudio;

platform::AudioOut gAudio;
PartitionPool gFlash;
sistra::Pool gPool(gFlash);
sistra::Engine gEngine;
sistra::Importer gImporter;
sistra::Project gProject;
sistra::Player gPlayer(gProject, gEngine);
// The project is shared by the UI, which edits it, and the audio task, which plays it. The
// audio task never waits for it: when the UI has it, the player keeps time and catches up.
SemaphoreHandle_t gProjectLock = nullptr;

// The worker asks the audio task to stop touching the pool before writing it.
std::atomic<bool> gPauseRequest{false};
std::atomic<bool> gPaused{false};

TaskHandle_t gAudioTask = nullptr;
TaskHandle_t gWorkerTask = nullptr;
std::atomic<uint32_t> gUsbEvents{0};
std::atomic<uint32_t> gPeakCycles{0};
std::atomic<uint32_t> gAverageCycles{0};
std::atomic<int> gActiveVoices{0};
bool gSdReady = false;

// ---- The worker ----

struct Job {
  char path[sistra::kPathLength];
  uint32_t size;
  uint32_t time;
  uint16_t rate;
};
QueueHandle_t gJobs = nullptr;
portMUX_TYPE gJobLock = portMUX_INITIALIZER_UNLOCKED;
sistra::JobStatus gJob;

void setJob(const sistra::JobStatus& status) {
  taskENTER_CRITICAL(&gJobLock);
  gJob = status;
  taskEXIT_CRITICAL(&gJobLock);
}

sistra::JobStatus readJob() {
  taskENTER_CRITICAL(&gJobLock);
  const sistra::JobStatus copy = gJob;
  taskEXIT_CRITICAL(&gJobLock);
  return copy;
}

void onProgress(float fraction, void*) {
  taskENTER_CRITICAL(&gJobLock);
  gJob.progress = fraction;
  taskEXIT_CRITICAL(&gJobLock);
}

bool pauseAudio() {
  gPauseRequest.store(true);
  if (!gAudioTask) return true;
  for (int i = 0; i < 100 && !gPaused.load(); ++i) vTaskDelay(pdMS_TO_TICKS(2));
  return gPaused.load();
}

void resumeAudio() {
  gPauseRequest.store(false);
  // Flash writes held the audio task up, so the DMA ran dry; that isn't a dropout anyone
  // heard, since the output was silent on purpose.
  gAudio.resetUnderruns();
}

void runImport(const Job& job) {
  sistra::JobStatus status;
  status.state = sistra::JobState::Running;
  status.total = 1;
  sistra::displayName(std::strrchr(job.path, '/') ? std::strrchr(job.path, '/') + 1 : job.path,
                      status.label, sizeof(status.label));
  setJob(status);

  char full[sistra::kPathLength + 16];
  samplePath(job.path, full, sizeof(full));
  static SdFile file;
  if (!file.open(full)) {
    status.state = sistra::JobState::Done;
    status.result = sistra::ImportResult::BadFile;
    setJob(status);
    return;
  }
  sistra::PoolEntry entry;
  entry.pathHash = sistra::hashText(job.path);
  entry.fileSize = job.size;
  entry.fileTime = job.time;
  const char* leaf = std::strrchr(job.path, '/');
  std::snprintf(entry.name, sizeof(entry.name), "%s", leaf ? leaf + 1 : job.path);

  pauseAudio();
  int index = -1;
  const sistra::ImportResult result =
      gImporter.run(file, gPool, entry, job.rate, nullptr, nullptr, onProgress, nullptr, &index);
  gPool.commit();
  resumeAudio();
  file.close();

  status.state = sistra::JobState::Done;
  status.result = result;
  status.poolIndex = index;
  status.done = 1;
  status.progress = 1.0f;
  setJob(status);
  ESP_LOGI(kTag, "load %s: %s", job.path, sistra::importResultText(result));
}

void workerTask(void*) {
  Job job;
  for (;;) {
    if (xQueueReceive(gJobs, &job, portMAX_DELAY) == pdTRUE) runImport(job);
  }
}

// ---- The audio task ----

void audioTask(void*) {
  gEngine.prepare();
  int16_t block[sistra::kBlockFrames] = {};
  uint32_t peak = 0;
  uint64_t total = 0;
  uint32_t blocks = 0;
  uint32_t blocksWritten = 0;
  for (;;) {
    if (gPauseRequest.load(std::memory_order_acquire)) {
      if (!gPaused.load()) {
        // Nothing may read the pool while it's written, so every voice stops here, after
        // one block to fade.
        gEngine.fadeAll();
        gEngine.render(block);
        gAudio.write(block);
        gEngine.killAll();
        gPaused.store(true, std::memory_order_release);
      }
      // The commands wait, and the music stands still until it can go on.
      gPlayer.hold();
      std::memset(block, 0, sizeof(block));
      gAudio.write(block);
      continue;
    }
    gPaused.store(false, std::memory_order_relaxed);

    const uint32_t start = esp_cpu_get_cycle_count();
    if (xSemaphoreTakeRecursive(gProjectLock, 0) == pdTRUE) {
      sistra::PlayerCommand c;
      while (gUiToAudio.pop(c)) gPlayer.command(c);
      midi::Event e;
      while (gUsbToAudio.pop(e)) gPlayer.midi(e);
      gPlayer.process();
      xSemaphoreGiveRecursive(gProjectLock);
    } else {
      gPlayer.skip();
    }
    gEngine.render(block);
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
      gActiveVoices.store(gEngine.activeVoices(), std::memory_order_relaxed);
      peak = 0;
      total = 0;
      blocks = 0;
    }
  }
}

// ---- What the screens see ----

class FirmwareBackend : public sistra::Backend {
 public:
  bool sdReady() const override { return gSdReady; }
  int listFolder(const char* path, sistra::FileInfo* out, int max) override {
    return gSdReady ? listSampleFolder(path, out, max) : -1;
  }
  const sistra::Pool& pool() const override { return gPool; }
  bool startImport(const char* path, uint32_t size, uint32_t time, uint16_t rate) override {
    if (!gJobs || readJob().state == sistra::JobState::Running) return false;
    Job job;
    std::snprintf(job.path, sizeof(job.path), "%s", path);
    job.size = size;
    job.time = time;
    job.rate = rate;
    sistra::JobStatus status;
    status.state = sistra::JobState::Running;
    std::snprintf(status.label, sizeof(status.label), "...");
    setJob(status);
    return xQueueSend(gJobs, &job, 0) == pdTRUE;
  }
  sistra::JobStatus job() const override { return readJob(); }
  void clearJob() override {
    if (readJob().state == sistra::JobState::Done) setJob(sistra::JobStatus{});
  }
  sistra::Project& project() override { return gProject; }
  void lock() override { xSemaphoreTakeRecursive(gProjectLock, portMAX_DELAY); }
  void unlock() override { xSemaphoreGiveRecursive(gProjectLock); }
  const sistra::Player& player() const override { return gPlayer; }
  void send(const sistra::PlayerCommand& c) override { gUiToAudio.push(c); }
};
FirmwareBackend gBackend;

}  // namespace

platform::AudioOut& audio() { return gAudio; }

void onUsbMidi(const midi::Event& e, void*) {
  gUsbEvents.fetch_add(1, std::memory_order_relaxed);
  gUsbToAudio.push(e);
}

esp_err_t poolBegin() {
  const esp_err_t err = gFlash.begin();
  if (err != ESP_OK) return err;
  if (!gPool.mount()) return ESP_FAIL;
  ESP_LOGI(kTag, "pool: %d samples, %lu of %lu KB", gPool.count(),
           static_cast<unsigned long>(gPool.usedBytes() / 1024),
           static_cast<unsigned long>(gPool.capacityBytes() / 1024));
  return ESP_OK;
}

void setSdReady(bool ready) { gSdReady = ready; }

esp_err_t engineStart() {
  gProjectLock = xSemaphoreCreateRecursiveMutex();
  if (!gProjectLock) return ESP_ERR_NO_MEM;
  gJobs = xQueueCreate(2, sizeof(Job));
  if (!gJobs) return ESP_ERR_NO_MEM;
  // The worker reads the SD card through FATFS and writes flash, both deep in the stack.
  if (xTaskCreatePinnedToCore(workerTask, "worker", 6144, nullptr, 5, &gWorkerTask, 0) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  if (xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 20, &gAudioTask, 1) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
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
  s.stackAudio = gAudioTask ? static_cast<int>(uxTaskGetStackHighWaterMark(gAudioTask)) : -1;
  s.stackWorker = gWorkerTask ? static_cast<int>(uxTaskGetStackHighWaterMark(gWorkerTask)) : -1;
  return s;
}

sistra::Backend& backend() { return gBackend; }

sistra::PoolSummary poolSummary() { return gPool.summary(); }

}  // namespace sistra_fw
