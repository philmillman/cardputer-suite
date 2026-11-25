#pragma once
#include <cstddef>
#include <cstdint>

#include "esp_err.h"

// The partition table comes from the firmware's partitions CSV, and each data partition is
// a file under the simulated flash folder, erased to 0xFF when first made.
typedef enum { ESP_PARTITION_TYPE_APP = 0x00, ESP_PARTITION_TYPE_DATA = 0x01 } esp_partition_type_t;
typedef int esp_partition_subtype_t;
#define ESP_PARTITION_SUBTYPE_ANY 0xff
typedef enum { ESP_PARTITION_MMAP_DATA, ESP_PARTITION_MMAP_INST } esp_partition_mmap_memory_t;
typedef uint32_t esp_partition_mmap_handle_t;

typedef struct {
  esp_partition_type_t type;
  esp_partition_subtype_t subtype;
  uint32_t address;
  uint32_t size;
  uint32_t erase_size;
  char label[17];
  bool encrypted;
  bool readonly;
} esp_partition_t;

const esp_partition_t* esp_partition_find_first(esp_partition_type_t type,
                                                esp_partition_subtype_t subtype,
                                                const char* label);
esp_err_t esp_partition_read(const esp_partition_t* p, size_t offset, void* out, size_t size);
esp_err_t esp_partition_write(const esp_partition_t* p, size_t offset, const void* data,
                              size_t size);
esp_err_t esp_partition_erase_range(const esp_partition_t* p, size_t offset, size_t size);
esp_err_t esp_partition_mmap(const esp_partition_t* p, size_t offset, size_t size,
                             esp_partition_mmap_memory_t memory, const void** out,
                             esp_partition_mmap_handle_t* handle);
void esp_partition_munmap(esp_partition_mmap_handle_t handle);
