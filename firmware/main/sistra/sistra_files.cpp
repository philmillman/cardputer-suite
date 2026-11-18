#include "sistra_files.h"

#include <dirent.h>
#include <sys/stat.h>

#include <cstring>

#include "esp_log.h"
#include "platform/sd_card.h"

namespace sistra_fw {
namespace {

constexpr const char* kTag = "pool";

}  // namespace

esp_err_t PartitionPool::begin() {
  partition_ = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                        static_cast<esp_partition_subtype_t>(0x40), "samples");
  if (!partition_) return ESP_ERR_NOT_FOUND;
  const void* mapped = nullptr;
  const esp_err_t err = esp_partition_mmap(partition_, 0, partition_->size,
                                           ESP_PARTITION_MMAP_DATA, &mapped, &handle_);
  if (err != ESP_OK) {
    ESP_LOGE(kTag, "mmap of %lu bytes failed: %s",
             static_cast<unsigned long>(partition_->size), esp_err_to_name(err));
    return err;
  }
  data_ = static_cast<const uint8_t*>(mapped);
  size_ = partition_->size;
  return ESP_OK;
}

bool PartitionPool::erase(uint32_t offset, uint32_t length) {
  return partition_ && esp_partition_erase_range(partition_, offset, length) == ESP_OK;
}

bool PartitionPool::write(uint32_t offset, const void* data, uint32_t length) {
  // esp_partition_write flushes the cache for what it wrote, so the mapping sees it.
  return partition_ && esp_partition_write(partition_, offset, data, length) == ESP_OK;
}

bool SdFile::open(const char* path) {
  close();
  file_ = std::fopen(path, "rb");
  if (!file_) return false;
  std::fseek(file_, 0, SEEK_END);
  const long end = std::ftell(file_);
  std::fseek(file_, 0, SEEK_SET);
  size_ = end > 0 ? static_cast<uint32_t>(end) : 0;
  at_ = 0;
  return true;
}

void SdFile::close() {
  if (file_) std::fclose(file_);
  file_ = nullptr;
  size_ = 0;
}

bool SdFile::read(uint32_t offset, void* out, uint32_t length) {
  if (!file_ || offset + length > size_) return false;
  // Imports read straight through, so a seek is only needed while finding the chunks.
  if (offset != at_ && std::fseek(file_, static_cast<long>(offset), SEEK_SET) != 0) return false;
  const size_t got = std::fread(out, 1, length, file_);
  at_ = offset + static_cast<uint32_t>(got);
  return got == length;
}

void samplePath(const char* relative, char* out, int size) {
  if (relative[0]) {
    std::snprintf(out, static_cast<size_t>(size), "%s%s/%s", platform::kSdMountPoint,
                  sistra::kSamplesFolder, relative);
  } else {
    std::snprintf(out, static_cast<size_t>(size), "%s%s", platform::kSdMountPoint,
                  sistra::kSamplesFolder);
  }
}

int listSampleFolder(const char* relative, sistra::FileInfo* out, int max) {
  char dirPath[sistra::kPathLength + 16];
  samplePath(relative, dirPath, sizeof(dirPath));
  DIR* dir = opendir(dirPath);
  if (!dir) return -1;
  int n = 0;
  char full[sistra::kPathLength + 72];
  while (n < max) {
    dirent* entry = readdir(dir);
    if (!entry) break;
    sistra::FileInfo& f = out[n];
    f = sistra::FileInfo{};
    if (std::strlen(entry->d_name) >= sizeof(f.name)) continue;  // too long to show
    std::snprintf(f.name, sizeof(f.name), "%s", entry->d_name);
    f.folder = entry->d_type == DT_DIR;
    if (!f.folder) {
      std::snprintf(full, sizeof(full), "%s/%s", dirPath, entry->d_name);
      struct stat st;
      if (stat(full, &st) == 0) {
        f.size = static_cast<uint32_t>(st.st_size);
        f.time = static_cast<uint32_t>(st.st_mtime);
      }
    }
    ++n;
  }
  closedir(dir);
  return n;
}

bool statSample(const char* relative, uint32_t& size, uint32_t& time) {
  char path[sistra::kPathLength + 16];
  samplePath(relative, path, sizeof(path));
  struct stat st;
  if (stat(path, &st) != 0) return false;
  size = static_cast<uint32_t>(st.st_size);
  time = static_cast<uint32_t>(st.st_mtime);
  return true;
}

}  // namespace sistra_fw
