#include "motion_task.h"

#include <atomic>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "motion/motion.h"
#include "nvs.h"
#include "platform/imu.h"

namespace app {
namespace {

constexpr const char* kTag = "motion";
constexpr const char* kNamespace = "motion";
constexpr const char* kLevelKey = "level";
constexpr int kPeriodMs = 10;
// Core 0, with the UI: core 1 is the audio's. Above TinyUSB and the workers, below DIN
// MIDI and the sequencer, which keep time.
constexpr int kPriority = 8;
constexpr uint32_t kStackBytes = 3072;

platform::Imu gImu;
motion::Tracker gTracker;
std::atomic<bool> gLevelRequested{false};
// For the System page, which reads from the UI task.
std::atomic<float> gRoll{0.0f};
std::atomic<float> gPitch{0.0f};
std::atomic<float> gAccel[3] = {{0.0f}, {0.0f}, {0.0f}};

void loadLevel() {
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) return;
  float level[2] = {0.0f, 0.0f};
  size_t size = sizeof(level);
  if (nvs_get_blob(handle, kLevelKey, level, &size) == ESP_OK && size == sizeof(level)) {
    gTracker.setOffset(level[0], level[1]);
  }
  nvs_close(handle);
}

void saveLevel() {
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) return;
  const float level[2] = {gTracker.offsetRoll(), gTracker.offsetPitch()};
  if (nvs_set_blob(handle, kLevelKey, level, sizeof(level)) == ESP_OK) nvs_commit(handle);
  nvs_close(handle);
}

void motionTask(void*) {
  int64_t last = esp_timer_get_time();
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(kPeriodMs));
    platform::ImuSample sample;
    if (!gImu.read(sample)) continue;
    const int64_t now = esp_timer_get_time();
    const float dt = static_cast<float>(now - last) * 1e-6f;
    last = now;

    motion::Reading reading;
    reading.ax = sample.ax;
    reading.ay = sample.ay;
    reading.az = sample.az;
    reading.gx = sample.gx;
    reading.gy = sample.gy;
    reading.gz = sample.gz;
    gTracker.update(reading, dt);
    if (gLevelRequested.exchange(false)) {
      gTracker.level();
      saveLevel();  // rare, and NVS writes are short
    }

    motion::Snapshot snapshot;
    snapshot.present = true;
    snapshot.tiltX = gTracker.tiltX();
    snapshot.tiltY = gTracker.tiltY();
    snapshot.shake = gTracker.shake();
    snapshot.shakes = gTracker.shakes();
    motion::publish(snapshot);
    gRoll.store(gTracker.rollDegrees(), std::memory_order_relaxed);
    gPitch.store(gTracker.pitchDegrees(), std::memory_order_relaxed);
    gAccel[0].store(sample.ax, std::memory_order_relaxed);
    gAccel[1].store(sample.ay, std::memory_order_relaxed);
    gAccel[2].store(sample.az, std::memory_order_relaxed);
  }
}

}  // namespace

bool motionBegin() {
  if (!gImu.begin()) return false;
  loadLevel();
  if (xTaskCreatePinnedToCore(motionTask, "motion", kStackBytes, nullptr, kPriority, nullptr, 0) !=
      pdPASS) {
    ESP_LOGE(kTag, "no task");
    return false;
  }
  return true;
}

MotionStatus motionStatus() {
  const motion::Snapshot s = motion::current();
  MotionStatus out;
  out.present = s.present;
  out.tiltX = s.tiltX;
  out.tiltY = s.tiltY;
  out.shake = s.shake;
  out.shakes = s.shakes;
  out.rollDegrees = gRoll.load(std::memory_order_relaxed);
  out.pitchDegrees = gPitch.load(std::memory_order_relaxed);
  out.ax = gAccel[0].load(std::memory_order_relaxed);
  out.ay = gAccel[1].load(std::memory_order_relaxed);
  out.az = gAccel[2].load(std::memory_order_relaxed);
  return out;
}

void motionLevel() { gLevelRequested.store(true); }

}  // namespace app
