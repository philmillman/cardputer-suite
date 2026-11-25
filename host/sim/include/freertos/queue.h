#pragma once
#include "freertos/FreeRTOS.h"

struct SimQueue;
using QueueHandle_t = SimQueue*;

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t itemSize);
BaseType_t xQueueSend(QueueHandle_t q, const void* item, TickType_t ticks);
BaseType_t xQueueReceive(QueueHandle_t q, void* out, TickType_t ticks);
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q);
#define xQueueSendToBack xQueueSend
