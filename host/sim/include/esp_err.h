// The desktop simulator's stand-ins for ESP-IDF, just enough of it for firmware/main and
// the components to build unchanged. See host/sim/README.md.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>

using esp_err_t = int;

#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_INVALID_SIZE 0x104
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_RESPONSE 0x108
#define ESP_ERR_INVALID_CRC 0x109
#define ESP_ERR_INVALID_VERSION 0x10A
#define ESP_ERR_NOT_FINISHED 0x10C
#define ESP_ERR_NOT_ALLOWED 0x10D
#define ESP_ERR_NVS_BASE 0x1100
#define ESP_ERR_NVS_NOT_INITIALIZED (ESP_ERR_NVS_BASE + 0x01)
#define ESP_ERR_NVS_NOT_FOUND (ESP_ERR_NVS_BASE + 0x02)
#define ESP_ERR_NVS_INVALID_LENGTH (ESP_ERR_NVS_BASE + 0x0c)
#define ESP_ERR_NVS_NO_FREE_PAGES (ESP_ERR_NVS_BASE + 0x0d)
#define ESP_ERR_NVS_NEW_VERSION_FOUND (ESP_ERR_NVS_BASE + 0x10)

const char* esp_err_to_name(esp_err_t err);

#define ESP_ERROR_CHECK(x)                                                         \
  do {                                                                             \
    const esp_err_t err_rc_ = (x);                                                 \
    if (err_rc_ != ESP_OK) {                                                       \
      std::fprintf(stderr, "ESP_ERROR_CHECK failed: %s at %s:%d\n",                \
                   esp_err_to_name(err_rc_), __FILE__, __LINE__);                  \
      std::abort();                                                                \
    }                                                                              \
  } while (0)
