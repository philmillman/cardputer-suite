#pragma once
#include "freertos/FreeRTOS.h"

struct SimTask;
using TaskHandle_t = SimTask*;
using TaskFunction_t = void (*)(void*);

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char* name, uint32_t stackBytes,
                                   void* arg, UBaseType_t priority, TaskHandle_t* out,
                                   BaseType_t core);
inline BaseType_t xTaskCreate(TaskFunction_t fn, const char* name, uint32_t stackBytes,
                              void* arg, UBaseType_t priority, TaskHandle_t* out) {
  return xTaskCreatePinnedToCore(fn, name, stackBytes, arg, priority, out, tskNO_AFFINITY);
}
// Ends the calling task when `task` is null; the simulator can't stop any other.
void vTaskDelete(TaskHandle_t task);
void vTaskDelay(TickType_t ticks);
TickType_t xTaskGetTickCount();
TaskHandle_t xTaskGetCurrentTaskHandle();
// Desktop threads have no stack to measure, so this is the task's whole stack.
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t task);
BaseType_t xTaskNotifyGive(TaskHandle_t task);
uint32_t ulTaskNotifyTake(BaseType_t clearOnExit, TickType_t ticks);
