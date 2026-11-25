#pragma once
#include "freertos/FreeRTOS.h"

struct SimSemaphore;
using SemaphoreHandle_t = SimSemaphore*;

SemaphoreHandle_t xSemaphoreCreateMutex();
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex();
SemaphoreHandle_t xSemaphoreCreateBinary();
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks);
BaseType_t xSemaphoreGive(SemaphoreHandle_t s);
#define xSemaphoreTakeRecursive(s, ticks) xSemaphoreTake(s, ticks)
#define xSemaphoreGiveRecursive(s) xSemaphoreGive(s)
void vSemaphoreDelete(SemaphoreHandle_t s);
