#pragma once
#include <cstddef>

#include "esp_err.h"

namespace platform {

constexpr const char* kSdMountPoint = "/sd";

esp_err_t sdMount();
bool sdMounted();
// Writes a file, reads it back and compares. Puts a short result in `message`.
bool sdSelfTest(char* message, size_t length);

}  // namespace platform
