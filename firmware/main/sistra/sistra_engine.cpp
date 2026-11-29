#include "sistra_engine.h"

#include <atomic>
#include <algorithm>
#include <cstring>

#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "midi/spsc_queue.h"
#include "motion/motion.h"
#include "sistra/engine.h"
#include "sistra/capture.h"
#include "sistra/import.h"
#include "sistra/player.h"
#include "sistra/project.h"
#include "sistra/pool.h"
#include "sistra/wav.h"
#include "sistra_bench.h"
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
sistra::Capture gCapture;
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
  enum Type : uint8_t { Import, Slots, Record, Crop };
  Type type = Import;
  // One file, for Import.
  char path[sistra::kPathLength];
  uint32_t size;
  uint32_t time;
  uint16_t rate;
  // Samples to leave in the pool: the project's.
  uint32_t keep[sistra::kProjectSamples];
  int keepCount = 0;
  // The frames to keep, for Crop, of the sample at `path` and `rate`.
  uint32_t from = 0;
  uint32_t to = 0;
  // Every slot of a project, for Slots.
  sistra::SampleSlot slots[sistra::kProjectSamples];
};
// Too big for a task's stack, so the worker's copy lives here.
Job gWorkerJob;

struct Keep {
  const uint32_t* hashes;
  int count;
};

bool kept(const sistra::PoolEntry& e, void* context) {
  const Keep* k = static_cast<const Keep*>(context);
  for (int i = 0; i < k->count; ++i) {
    if (k->hashes[i] == e.pathHash) return true;
  }
  return false;
}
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
  const char* leaf = std::strrchr(job.path, '/');
  sistra::displayName(leaf ? leaf + 1 : job.path, status.label, sizeof(status.label));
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
  std::snprintf(entry.name, sizeof(entry.name), "%s", leaf ? leaf + 1 : job.path);

  Keep keep{job.keep, job.keepCount};
  pauseAudio();
  int index = -1;
  const sistra::ImportResult result =
      gImporter.run(file, gPool, entry, job.rate, kept, &keep, onProgress, nullptr, &index);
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

// A project's samples: whatever isn't in the pool, or has changed on the card, comes in,
// and all of them stay.
void runSlots(const Job& job) {
  sistra::JobStatus status;
  status.state = sistra::JobState::Running;
  uint32_t hashes[sistra::kProjectSamples];
  int count = 0;
  for (const sistra::SampleSlot& slot : job.slots) {
    if (slot.used()) hashes[count++] = sistra::hashText(slot.path);
  }
  status.total = count;
  setJob(status);
  Keep keep{hashes, count};
  bool paused = false;
  sistra::ImportResult worst = sistra::ImportResult::Ok;
  static SdFile file;
  for (const sistra::SampleSlot& slot : job.slots) {
    if (!slot.used()) continue;
    uint32_t size = 0;
    uint32_t time = 0;
    const uint32_t hash = sistra::hashText(slot.path);
    const bool onCard = statSample(slot.path, size, time);
    // A file that's gone from the card still plays from the pool if it's there.
    const bool have = onCard ? gPool.find(hash, size, time, slot.rate) >= 0
                             : gPool.findPath(hash, slot.rate) >= 0;
    if (!have && onCard) {
      const char* leaf = std::strrchr(slot.path, '/');
      sistra::displayName(leaf ? leaf + 1 : slot.path, status.label, sizeof(status.label));
      setJob(status);
      char full[sistra::kPathLength + 16];
      samplePath(slot.path, full, sizeof(full));
      if (file.open(full)) {
        if (!paused) paused = pauseAudio();
        sistra::PoolEntry entry;
        entry.pathHash = hash;
        entry.fileSize = size;
        entry.fileTime = time;
        std::snprintf(entry.name, sizeof(entry.name), "%s", leaf ? leaf + 1 : slot.path);
        const sistra::ImportResult r =
            gImporter.run(file, gPool, entry, slot.rate, kept, &keep);
        if (r != sistra::ImportResult::Ok && r != sistra::ImportResult::AlreadyThere) worst = r;
        file.close();
      } else {
        worst = sistra::ImportResult::BadFile;
      }
    } else if (!have) {
      worst = sistra::ImportResult::BadFile;
    }
    ++status.done;
    status.progress = static_cast<float>(status.done) / static_cast<float>(count ? count : 1);
    setJob(status);
  }
  if (paused) {
    gPool.commit();
    resumeAudio();
  }
  status.state = sistra::JobState::Done;
  status.result = worst;
  status.progress = 1.0f;
  setJob(status);
}

// Frames on their way to the SD card, for the worker's jobs: one at a time, so one buffer.
int16_t gCopyBuffer[2048];

// Empties the capture into a new WAV until the recording stops.
void runRecord(const Job& job) {
  sistra::JobStatus status;
  status.state = sistra::JobState::Running;
  std::snprintf(status.label, sizeof(status.label), "Recording");
  setJob(status);
  char full[sistra::kPathLength + 16];
  samplePath(job.path, full, sizeof(full));
  FILE* f = std::fopen(full, "wb");
  uint8_t header[sistra::kWavHeaderBytes];
  sistra::writeWavHeader(header, sistra::kSampleRate, 0);
  bool ok = f && std::fwrite(header, 1, sizeof(header), f) == sizeof(header);
  int16_t* const buffer = gCopyBuffer;
  uint32_t written = 0;
  for (;;) {
    const int n = gCapture.read(buffer, 2048);
    if (n > 0) {
      if (ok) ok = std::fwrite(buffer, 2, static_cast<size_t>(n), f) == static_cast<size_t>(n);
      written += static_cast<uint32_t>(n);
      status.progress = static_cast<float>(gCapture.frames()) /
                        static_cast<float>(sistra::Capture::kMaxFrames);
      setJob(status);
      continue;
    }
    const sistra::Capture::State state = gCapture.state();
    if (state == sistra::Capture::State::Idle || state == sistra::Capture::State::Stopping) break;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  gCapture.finish();
  if (f) {
    // Now it knows how long it is.
    sistra::writeWavHeader(header, sistra::kSampleRate, written);
    if (ok && std::fseek(f, 0, SEEK_SET) == 0) {
      ok = std::fwrite(header, 1, sizeof(header), f) == sizeof(header);
    }
    if (std::fclose(f) != 0) ok = false;
  }
  if (written == 0 || !ok) std::remove(full);
  status.state = sistra::JobState::Done;
  status.result = ok ? sistra::ImportResult::Ok : sistra::ImportResult::FlashError;
  status.done = ok ? static_cast<int>(written) : 0;
  std::snprintf(status.label, sizeof(status.label), "%s", job.path);
  std::snprintf(status.path, sizeof(status.path), "%s", job.path);
  setJob(status);
  ESP_LOGI(kTag, "recorded %s: %lu frames%s", job.path, static_cast<unsigned long>(written),
           gCapture.overflowed() ? ", some lost" : "");
}

bool sampleExists(const char* path, void*) {
  uint32_t size = 0;
  uint32_t time = 0;
  return statSample(path, size, time);
}

// Writes part of a pool sample to a new WAV beside its file, then loads that.
void runCrop(const Job& job) {
  sistra::JobStatus status;
  status.state = sistra::JobState::Running;
  std::snprintf(status.label, sizeof(status.label), "Cropping");
  setJob(status);
  auto fail = [&](sistra::ImportResult why) {
    status.state = sistra::JobState::Done;
    status.result = why;
    setJob(status);
  };
  const int index = gPool.findPath(sistra::hashText(job.path), job.rate);
  if (index < 0 || job.to > gPool.entry(index).frames || job.to <= job.from) {
    fail(sistra::ImportResult::BadFile);
    return;
  }
  char path[sistra::kPathLength];
  if (!sistra::cropPath(job.path, path, sizeof(path), sampleExists, nullptr)) {
    fail(sistra::ImportResult::BadFile);
    return;
  }
  char full[sistra::kPathLength + 16];
  samplePath(path, full, sizeof(full));
  FILE* f = std::fopen(full, "wb");
  if (!f) {
    fail(sistra::ImportResult::FlashError);
    return;
  }
  const uint32_t frames = job.to - job.from;
  uint8_t header[sistra::kWavHeaderBytes];
  sistra::writeWavHeader(header, sistra::poolHz(job.rate), frames);
  bool ok = std::fwrite(header, 1, sizeof(header), f) == sizeof(header);
  // Through RAM: the pool is mapped flash, which the SD card's DMA can't read. An ADPCM
  // sample is written out decoded, and coded again when it goes back in.
  int16_t* const buffer = gCopyBuffer;
  const sistra::SampleRef source = sistra::sampleRef(gPool, index);
  for (uint32_t done = 0; ok && done < frames;) {
    const uint32_t n = std::min<uint32_t>(2048, frames - done);
    sistra::readFrames(source, job.from + done, n, buffer);
    ok = std::fwrite(buffer, 2, n, f) == n;
    done += n;
    status.progress = 0.5f * static_cast<float>(done) / static_cast<float>(frames);
    setJob(status);
  }
  if (std::fclose(f) != 0) ok = false;
  if (!ok) {
    std::remove(full);
    fail(sistra::ImportResult::FlashError);
    return;
  }
  // Now into the pool, as any sample from the card.
  uint32_t size = 0;
  uint32_t time = 0;
  statSample(path, size, time);
  static SdFile file;
  if (!file.open(full)) {
    fail(sistra::ImportResult::BadFile);
    return;
  }
  sistra::PoolEntry entry;
  entry.pathHash = sistra::hashText(path);
  entry.fileSize = size;
  entry.fileTime = time;
  const char* leaf = std::strrchr(path, '/');
  std::snprintf(entry.name, sizeof(entry.name), "%s", leaf ? leaf + 1 : path);
  Keep keep{job.keep, job.keepCount};
  pauseAudio();
  int added = -1;
  const sistra::ImportResult result =
      gImporter.run(file, gPool, entry, job.rate, kept, &keep, nullptr, nullptr, &added);
  gPool.commit();
  resumeAudio();
  file.close();
  status.state = sistra::JobState::Done;
  status.result = result;
  status.poolIndex = added;
  status.progress = 1.0f;
  std::snprintf(status.label, sizeof(status.label), "%s", path);
  std::snprintf(status.path, sizeof(status.path), "%s", path);
  setJob(status);
  ESP_LOGI(kTag, "cropped %s to %s: %s", job.path, path, sistra::importResultText(result));
}

void workerTask(void*) {
  for (;;) {
    if (xQueueReceive(gJobs, &gWorkerJob, portMAX_DELAY) != pdTRUE) continue;
    if (gWorkerJob.type == Job::Slots) {
      runSlots(gWorkerJob);
    } else if (gWorkerJob.type == Job::Record) {
      runRecord(gWorkerJob);
    } else if (gWorkerJob.type == Job::Crop) {
      runCrop(gWorkerJob);
    } else {
      runImport(gWorkerJob);
    }
  }
}

// ---- The audio task ----

void audioTask(void*) {
#ifdef SISTRA_BENCH
  benchEngine(gEngine, gPool);
#endif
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

    const motion::Snapshot motion = motion::current();
    gPlayer.setMotion(motion.tiltX, motion.tiltY, motion.shakes);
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
    // The mic's block from the same clock, for the meter and for recording.
    int16_t mic[sistra::kBlockFrames];
    gCapture.process(gAudio.read(mic) ? mic : nullptr, block);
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
  bool startImport(const char* path, uint32_t size, uint32_t time, uint16_t rate,
                   const uint32_t* keep, int keepCount) override {
    if (!gJobs || readJob().state == sistra::JobState::Running) return false;
    static Job job;  // the UI's copy, too big for its stack
    job = Job{};
    job.type = Job::Import;
    std::snprintf(job.path, sizeof(job.path), "%s", path);
    job.size = size;
    job.time = time;
    job.rate = rate;
    job.keepCount = keep ? std::min(keepCount, sistra::kProjectSamples) : 0;
    for (int i = 0; i < job.keepCount; ++i) job.keep[i] = keep[i];
    return queueJob(job);
  }
  bool startLoadSlots(const sistra::SampleSlot* slots, int count) override {
    if (!gJobs || !gSdReady || readJob().state == sistra::JobState::Running) return false;
    static Job job;
    job = Job{};
    job.type = Job::Slots;
    for (int i = 0; i < count && i < sistra::kProjectSamples; ++i) job.slots[i] = slots[i];
    return queueJob(job);
  }
  bool startCrop(const char* path, uint16_t rate, uint32_t from, uint32_t to,
                 const uint32_t* keep, int keepCount) override {
    if (!gJobs || !gSdReady || readJob().state == sistra::JobState::Running) return false;
    static Job job;
    job = Job{};
    job.type = Job::Crop;
    std::snprintf(job.path, sizeof(job.path), "%s", path);
    job.rate = rate;
    job.from = from;
    job.to = to;
    job.keepCount = keep ? std::min(keepCount, sistra::kProjectSamples) : 0;
    for (int i = 0; i < job.keepCount; ++i) job.keep[i] = keep[i];
    return queueJob(job);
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
  void setSample(int slot, const sistra::SampleRef& sample) override {
    gPlayer.setSample(slot, sample);
  }
  uint64_t nowMicros() const override { return static_cast<uint64_t>(esp_timer_get_time()); }
  int listProjects(sistra::FileInfo* out, int max) override {
    return gSdReady ? listProjectFiles(out, max) : -1;
  }
  int readProject(const char* name, uint8_t* out, int capacity) override {
    return gSdReady ? readProjectFile(name, out, capacity) : -1;
  }
  bool writeProject(const char* name, const uint8_t* data, int size) override {
    return gSdReady && writeProjectFile(name, data, size);
  }

  bool hasMic() const override { return gAudio.hasMic(); }
  bool startRecording(sistra::RecordSource source, float threshold) override {
    if (!gJobs || !gSdReady || readJob().state == sistra::JobState::Running) return false;
    if (source == sistra::RecordSource::Mic && !gAudio.hasMic()) return false;
    static Job job;
    job = Job{};
    job.type = Job::Record;
    if (!nextRecordingPath(job.path, sizeof(job.path))) return false;
    gCapture.arm(source, threshold);
    if (queueJob(job)) return true;
    gCapture.stop();
    gCapture.finish();
    return false;
  }
  void stopRecording() override { gCapture.stop(); }
  sistra::Capture::State recordState() const override { return gCapture.state(); }
  uint32_t recordedFrames() const override { return gCapture.frames(); }
  void listen(sistra::RecordSource source) override { gCapture.listen(source); }
  float takeInputPeak() override { return gCapture.takePeak(); }
  void setMicGain(uint8_t db) override { gAudio.setMicGain(db, 12); }

 private:
  static bool queueJob(const Job& job) {
    sistra::JobStatus status;
    status.state = sistra::JobState::Running;
    std::snprintf(status.label, sizeof(status.label), "...");
    setJob(status);
    if (xQueueSend(gJobs, &job, 0) == pdTRUE) return true;
    setJob(sistra::JobStatus{});
    return false;
  }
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
