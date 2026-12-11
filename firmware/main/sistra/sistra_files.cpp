#include "sistra_files.h"

#include <dirent.h>
#include <sys/stat.h>

#include <cstring>
#include <strings.h>

#include "esp_log.h"
#include "platform/sd_card.h"

namespace sistra_fw {
namespace {

constexpr const char* kTag = "pool";

}  // namespace

esp_err_t PartitionPool::begin() {
  // By its label alone: the board's own table has it as subtype 0x40, and the single image
  // for M5Burner and Launcher as SPIFFS, the kind Launcher makes (web/build.py).
  partition_ = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY,
                                        "samples");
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

namespace {

void projectPath(const char* name, char* out, size_t size) {
  if (!name || !name[0]) {
    std::snprintf(out, size, "%s%s", platform::kSdMountPoint, sistra::kWorkingCopy);
  } else {
    std::snprintf(out, size, "%s%s/%s%s", platform::kSdMountPoint, sistra::kProjectsFolder, name,
                  sistra::kProjectExtension);
  }
}

// Makes /sistra and /sistra/projects if they aren't there.
void makeFolders() {
  char path[48];
  std::snprintf(path, sizeof(path), "%s/sistra", platform::kSdMountPoint);
  mkdir(path, 0775);
  std::snprintf(path, sizeof(path), "%s%s", platform::kSdMountPoint, sistra::kProjectsFolder);
  mkdir(path, 0775);
}

}  // namespace

bool nextRecordingPath(char* out, int size) {
  char dirPath[sistra::kPathLength + 16];
  samplePath(sistra::kRecordingsFolder, dirPath, sizeof(dirPath));
  char samples[32];
  samplePath("", samples, sizeof(samples));
  mkdir(samples, 0775);
  mkdir(dirPath, 0775);
  int highest = 0;
  if (DIR* dir = opendir(dirPath)) {
    while (dirent* entry = readdir(dir)) {
      int n = 0;
      if (std::sscanf(entry->d_name, "rec-%d.wav", &n) == 1 && n > highest) highest = n;
    }
    closedir(dir);
  }
  if (highest >= 999) return false;
  std::snprintf(out, static_cast<size_t>(size), "%s/rec-%03d.wav", sistra::kRecordingsFolder,
                highest + 1);
  return true;
}

int listProjectFiles(sistra::FileInfo* out, int max) {
  char dirPath[48];
  std::snprintf(dirPath, sizeof(dirPath), "%s%s", platform::kSdMountPoint, sistra::kProjectsFolder);
  DIR* dir = opendir(dirPath);
  if (!dir) return 0;  // nothing saved yet
  int n = 0;
  const size_t extLen = std::strlen(sistra::kProjectExtension);
  while (n < max) {
    dirent* entry = readdir(dir);
    if (!entry) break;
    const size_t len = std::strlen(entry->d_name);
    if (entry->d_type == DT_DIR || len <= extLen || entry->d_name[0] == '.') continue;
    if (strcasecmp(entry->d_name + len - extLen, sistra::kProjectExtension) != 0) continue;
    if (len - extLen >= static_cast<size_t>(sistra::kProjectNameLength)) continue;
    out[n] = sistra::FileInfo{};
    std::snprintf(out[n].name, sizeof(out[n].name), "%.*s", static_cast<int>(len - extLen),
                  entry->d_name);
    ++n;
  }
  closedir(dir);
  return n;
}

int readProjectFile(const char* name, uint8_t* out, int capacity) {
  char path[sistra::kProjectNameLength + 48];
  projectPath(name, path, sizeof(path));
  struct stat st;
  if (stat(path, &st) != 0 || st.st_size <= 0 || st.st_size > 64 * 1024) return -1;
  const int size = static_cast<int>(st.st_size);
  if (!out) return size;
  if (capacity < size) return -1;
  FILE* f = std::fopen(path, "rb");
  if (!f) return -1;
  const size_t got = std::fread(out, 1, static_cast<size_t>(size), f);
  std::fclose(f);
  return got == static_cast<size_t>(size) ? size : -1;
}

bool writeProjectFile(const char* name, const uint8_t* data, int size) {
  makeFolders();
  char path[sistra::kProjectNameLength + 48];
  projectPath(name, path, sizeof(path));
  // Written beside it first, so a write cut short leaves the old one.
  char fresh[sizeof(path) + 4];
  std::snprintf(fresh, sizeof(fresh), "%s.new", path);
  FILE* f = std::fopen(fresh, "wb");
  if (!f) return false;
  const bool ok = std::fwrite(data, 1, static_cast<size_t>(size), f) == static_cast<size_t>(size);
  if (std::fclose(f) != 0 || !ok) {
    std::remove(fresh);
    return false;
  }
  std::remove(path);
  return std::rename(fresh, path) == 0;
}

}  // namespace sistra_fw
