// FreeRTOS tasks, semaphores and queues on desktop threads.
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

struct SimTask {
  const char* name = "";
  uint32_t stackBytes = 0;
  std::mutex lock;
  std::condition_variable wake;
  uint32_t notifications = 0;
};

namespace {

thread_local SimTask* tCurrent = nullptr;

// Thrown by vTaskDelete(nullptr) to end the task's thread.
struct TaskEnded {};

template <typename Pred>
bool waitFor(std::condition_variable& cv, std::unique_lock<std::mutex>& lock, TickType_t ticks,
             Pred pred) {
  if (ticks == portMAX_DELAY) {
    cv.wait(lock, pred);
    return true;
  }
  return cv.wait_for(lock, std::chrono::milliseconds(ticks), pred);
}

}  // namespace

// ---- Tasks ----

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char* name, uint32_t stackBytes,
                                   void* arg, UBaseType_t, TaskHandle_t* out, BaseType_t) {
  auto* task = new SimTask;
  task->name = name;
  task->stackBytes = stackBytes;
  if (out) *out = task;
  std::thread([fn, arg, task]() {
    tCurrent = task;
    try {
      fn(arg);
    } catch (const TaskEnded&) {
    }
  }).detach();
  return pdPASS;
}

void vTaskDelete(TaskHandle_t task) {
  if (task == nullptr || task == tCurrent) throw TaskEnded{};
}

void vTaskDelay(TickType_t ticks) {
  // A delay of 0 only yields on the board; here it yields too.
  if (ticks == 0) {
    std::this_thread::yield();
    return;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(ticks));
}

TickType_t xTaskGetTickCount() {
  static const auto start = std::chrono::steady_clock::now();
  return static_cast<TickType_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - start)
                                     .count());
}

TaskHandle_t xTaskGetCurrentTaskHandle() {
  // The firmware's main task and any thread the simulator made get a handle on first ask.
  if (!tCurrent) {
    tCurrent = new SimTask;
    tCurrent->name = "main";
    tCurrent->stackBytes = 8192;
  }
  return tCurrent;
}

UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task) {
  if (!task) task = xTaskGetCurrentTaskHandle();
  return task->stackBytes;
}

BaseType_t xTaskNotifyGive(TaskHandle_t task) {
  {
    std::lock_guard<std::mutex> lock(task->lock);
    ++task->notifications;
  }
  task->wake.notify_all();
  return pdPASS;
}

uint32_t ulTaskNotifyTake(BaseType_t clearOnExit, TickType_t ticks) {
  SimTask* task = xTaskGetCurrentTaskHandle();
  std::unique_lock<std::mutex> lock(task->lock);
  waitFor(task->wake, lock, ticks, [task] { return task->notifications > 0; });
  const uint32_t value = task->notifications;
  if (value > 0) task->notifications = clearOnExit ? 0 : value - 1;
  return value;
}

// ---- Semaphores ----

struct SimSemaphore {
  enum Kind { kMutex, kRecursive, kBinary } kind;
  std::mutex lock;
  std::condition_variable changed;
  std::thread::id owner;
  int depth = 0;   // mutexes: how many takes the owner holds
  int count = 0;   // binary: 1 when given
};

namespace {
SemaphoreHandle_t make(SimSemaphore::Kind kind) {
  auto* s = new SimSemaphore;
  s->kind = kind;
  return s;
}
}  // namespace

SemaphoreHandle_t xSemaphoreCreateMutex() { return make(SimSemaphore::kMutex); }
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return make(SimSemaphore::kRecursive); }
SemaphoreHandle_t xSemaphoreCreateBinary() { return make(SimSemaphore::kBinary); }

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks) {
  std::unique_lock<std::mutex> lock(s->lock);
  if (s->kind == SimSemaphore::kBinary) {
    if (!waitFor(s->changed, lock, ticks, [s] { return s->count > 0; })) return pdFALSE;
    s->count = 0;
    return pdTRUE;
  }
  const auto me = std::this_thread::get_id();
  if (s->kind == SimSemaphore::kRecursive && s->depth > 0 && s->owner == me) {
    ++s->depth;
    return pdTRUE;
  }
  if (!waitFor(s->changed, lock, ticks, [s] { return s->depth == 0; })) return pdFALSE;
  s->owner = me;
  s->depth = 1;
  return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t s) {
  {
    std::lock_guard<std::mutex> lock(s->lock);
    if (s->kind == SimSemaphore::kBinary) {
      if (s->count) return pdFALSE;
      s->count = 1;
    } else {
      if (s->depth == 0) return pdFALSE;
      --s->depth;
    }
  }
  s->changed.notify_all();
  return pdTRUE;
}

void vSemaphoreDelete(SemaphoreHandle_t s) { delete s; }

// ---- Queues ----

struct SimQueue {
  size_t length = 0;
  size_t itemSize = 0;
  std::mutex lock;
  std::condition_variable changed;
  std::deque<std::vector<uint8_t>> items;
};

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t itemSize) {
  auto* q = new SimQueue;
  q->length = length;
  q->itemSize = itemSize;
  return q;
}

BaseType_t xQueueSend(QueueHandle_t q, const void* item, TickType_t ticks) {
  std::unique_lock<std::mutex> lock(q->lock);
  if (!waitFor(q->changed, lock, ticks, [q] { return q->items.size() < q->length; })) {
    return pdFALSE;
  }
  const auto* bytes = static_cast<const uint8_t*>(item);
  q->items.emplace_back(bytes, bytes + q->itemSize);
  lock.unlock();
  q->changed.notify_all();
  return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t q, void* out, TickType_t ticks) {
  std::unique_lock<std::mutex> lock(q->lock);
  if (!waitFor(q->changed, lock, ticks, [q] { return !q->items.empty(); })) return pdFALSE;
  std::memcpy(out, q->items.front().data(), q->itemSize);
  q->items.pop_front();
  lock.unlock();
  q->changed.notify_all();
  return pdTRUE;
}

UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q) {
  std::lock_guard<std::mutex> lock(q->lock);
  return static_cast<UBaseType_t>(q->items.size());
}
