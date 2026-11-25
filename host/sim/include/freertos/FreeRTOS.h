// FreeRTOS as the firmware uses it, on desktop threads. Tasks are std::threads, ticks are
// milliseconds (CONFIG_FREERTOS_HZ=1000 on the board), and a critical section is a mutex.
#pragma once
#include <cstdint>
#include <mutex>

using TickType_t = uint32_t;
using BaseType_t = int;
using UBaseType_t = unsigned;

#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdFAIL 0
#define portMAX_DELAY 0xFFFFFFFFu
#define configTICK_RATE_HZ 1000
#define portTICK_PERIOD_MS 1
#define pdMS_TO_TICKS(ms) static_cast<TickType_t>(ms)
#define tskIDLE_PRIORITY 0
#define tskNO_AFFINITY 0x7FFFFFFF

// A spinlock on the board. Recursive, as ESP-IDF's critical sections nest.
struct portMUX_TYPE {
  std::recursive_mutex mutex;
};
#define portMUX_INITIALIZER_UNLOCKED \
  {}
#define taskENTER_CRITICAL(mux) (mux)->mutex.lock()
#define taskEXIT_CRITICAL(mux) (mux)->mutex.unlock()
#define taskENTER_CRITICAL_ISR(mux) (mux)->mutex.lock()
#define taskEXIT_CRITICAL_ISR(mux) (mux)->mutex.unlock()
#define portENTER_CRITICAL(mux) (mux)->mutex.lock()
#define portEXIT_CRITICAL(mux) (mux)->mutex.unlock()
