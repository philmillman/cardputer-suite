#pragma once
#include <cstddef>

#include "esp_err.h"

// A LittleFS partition is a folder under the simulated flash folder.
typedef struct {
  const char* base_path;
  const char* partition_label;
  const void* partition;
  unsigned format_if_mount_failed : 1;
  unsigned read_only : 1;
  unsigned dont_mount : 1;
  unsigned grow_on_mount : 1;
} esp_vfs_littlefs_conf_t;

esp_err_t esp_vfs_littlefs_register(const esp_vfs_littlefs_conf_t* conf);
esp_err_t esp_littlefs_info(const char* partition_label, size_t* total, size_t* used);
