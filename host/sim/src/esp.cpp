// ESP-IDF's system calls, NVS, LittleFS and partitions, on this computer.
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "esp_cpu.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sim/sim.h"

namespace {

const auto gStart = std::chrono::steady_clock::now();

void makeDirs(const std::string& path) {
  for (size_t i = 1; i <= path.size(); ++i) {
    if (i == path.size() || path[i] == '/') ::mkdir(path.substr(0, i).c_str(), 0775);
  }
}

bool readWhole(const std::string& path, std::vector<uint8_t>& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), {});
  return true;
}

bool writeWhole(const std::string& path, const void* data, size_t size) {
  const std::string temp = path + ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out) return false;
  }
  return ::rename(temp.c_str(), path.c_str()) == 0;
}

size_t folderBytes(const std::string& dir) {
  size_t total = 0;
  DIR* d = ::opendir(dir.c_str());
  if (!d) return 0;
  while (dirent* e = ::readdir(d)) {
    if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0) continue;
    const std::string path = dir + "/" + e->d_name;
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) continue;
    // LittleFS rounds every file up to its 4K blocks.
    total += S_ISDIR(st.st_mode) ? folderBytes(path) : (static_cast<size_t>(st.st_size) + 4095) / 4096 * 4096;
  }
  ::closedir(d);
  return total;
}

void removeTree(const std::string& path) {
  if (DIR* d = ::opendir(path.c_str())) {
    while (dirent* e = ::readdir(d)) {
      if (std::strcmp(e->d_name, ".") == 0 || std::strcmp(e->d_name, "..") == 0) continue;
      removeTree(path + "/" + e->d_name);
    }
    ::closedir(d);
    ::rmdir(path.c_str());
  } else {
    ::unlink(path.c_str());
  }
}

// ---- Partitions ----

// Each partition is held whole in memory, which is what a mapping hands out, and every
// change goes to its file too.
struct Partition {
  esp_partition_t info{};
  std::string path;
  std::vector<uint8_t> image;
  int fd = -1;
};
std::vector<Partition>* gPartitions = nullptr;
std::mutex gPartitionLock;

uint32_t parseSize(std::string text) {
  while (!text.empty() && text.back() == ' ') text.pop_back();
  if (text.empty()) return 0;
  uint32_t scale = 1;
  const char unit = static_cast<char>(std::toupper(static_cast<unsigned char>(text.back())));
  if (unit == 'K' || unit == 'M') {
    scale = unit == 'K' ? 1024 : 1024 * 1024;
    text.pop_back();
  }
  return static_cast<uint32_t>(std::stoul(text, nullptr, 0)) * scale;
}

int parseSubtype(const std::string& text) {
  static const std::map<std::string, int> names = {
      {"factory", 0x00}, {"ota_0", 0x10}, {"ota_1", 0x11}, {"ota", 0x00}, {"phy", 0x01},
      {"nvs", 0x02},     {"fat", 0x81},   {"spiffs", 0x82}, {"littlefs", 0x83}};
  auto it = names.find(text);
  return it != names.end() ? it->second : static_cast<int>(std::stoul(text, nullptr, 0));
}

std::vector<Partition>& partitions() {
  static std::mutex tableLock;
  std::lock_guard<std::mutex> lock(tableLock);
  if (gPartitions) return *gPartitions;
  gPartitions = new std::vector<Partition>;
  std::ifstream csv(sim::config().partitionsCsv);
  std::string line;
  while (std::getline(csv, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> fields;
    size_t start = 0;
    for (;;) {
      size_t comma = line.find(',', start);
      std::string field = line.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
      field.erase(0, field.find_first_not_of(" \t"));
      field.erase(field.find_last_not_of(" \t\r") + 1);
      fields.push_back(field);
      if (comma == std::string::npos) break;
      start = comma + 1;
    }
    if (fields.size() < 5) continue;
    Partition p;
    std::snprintf(p.info.label, sizeof(p.info.label), "%s", fields[0].c_str());
    p.info.type = fields[1] == "app" ? ESP_PARTITION_TYPE_APP : ESP_PARTITION_TYPE_DATA;
    p.info.subtype = parseSubtype(fields[2]);
    p.info.address = parseSize(fields[3]);
    p.info.size = parseSize(fields[4]);
    p.info.erase_size = 4096;
    p.path = sim::config().flashDir + "/partitions/" + fields[0] + ".bin";
    gPartitions->push_back(p);
  }
  return *gPartitions;
}

Partition* findPartition(const esp_partition_t* p) {
  for (Partition& q : partitions()) {
    if (&q.info == p) return &q;
  }
  return nullptr;
}

// Reads the partition's file into memory, making it erased the first time.
bool loadPartition(Partition& p) {
  if (p.fd >= 0) return true;
  makeDirs(sim::config().flashDir + "/partitions");
  p.image.assign(p.info.size, 0xFF);
  int fd = ::open(p.path.c_str(), O_RDWR);
  if (fd >= 0) {
    size_t at = 0;
    while (at < p.image.size()) {
      const ssize_t n = ::pread(fd, p.image.data() + at, p.image.size() - at, static_cast<off_t>(at));
      if (n <= 0) break;
      at += static_cast<size_t>(n);
    }
  } else {
    fd = ::open(p.path.c_str(), O_RDWR | O_CREAT, 0644);
    if (fd < 0) return false;
    if (::pwrite(fd, p.image.data(), p.image.size(), 0) != static_cast<ssize_t>(p.image.size())) {
      ::close(fd);
      return false;
    }
  }
  p.fd = fd;
  return true;
}

bool store(Partition& p, size_t offset, size_t size) {
  return ::pwrite(p.fd, p.image.data() + offset, size, static_cast<off_t>(offset)) ==
         static_cast<ssize_t>(size);
}

bool inRange(const Partition& p, size_t offset, size_t size) {
  return offset <= p.info.size && size <= p.info.size - offset;
}

// ---- NVS ----

std::mutex gNvsLock;
std::map<nvs_handle_t, std::string> gNvsHandles;
nvs_handle_t gNextHandle = 1;

std::string nvsPath(nvs_handle_t handle, const char* key) {
  std::lock_guard<std::mutex> lock(gNvsLock);
  auto it = gNvsHandles.find(handle);
  if (it == gNvsHandles.end()) return "";
  return it->second + "/" + key;
}

std::map<std::string, size_t>& littlefsSizes() {
  static std::map<std::string, size_t> sizes;
  return sizes;
}

}  // namespace

// ---- Errors, logs, time ----

const char* esp_err_to_name(esp_err_t err) {
  switch (err) {
    case ESP_OK: return "ESP_OK";
    case ESP_FAIL: return "ESP_FAIL";
    case ESP_ERR_NO_MEM: return "ESP_ERR_NO_MEM";
    case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE: return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_INVALID_SIZE: return "ESP_ERR_INVALID_SIZE";
    case ESP_ERR_NOT_FOUND: return "ESP_ERR_NOT_FOUND";
    case ESP_ERR_NOT_SUPPORTED: return "ESP_ERR_NOT_SUPPORTED";
    case ESP_ERR_TIMEOUT: return "ESP_ERR_TIMEOUT";
    case ESP_ERR_INVALID_RESPONSE: return "ESP_ERR_INVALID_RESPONSE";
    case ESP_ERR_INVALID_CRC: return "ESP_ERR_INVALID_CRC";
    case ESP_ERR_INVALID_VERSION: return "ESP_ERR_INVALID_VERSION";
    case ESP_ERR_NOT_FINISHED: return "ESP_ERR_NOT_FINISHED";
    case ESP_ERR_NOT_ALLOWED: return "ESP_ERR_NOT_ALLOWED";
    case ESP_ERR_NVS_NOT_INITIALIZED: return "ESP_ERR_NVS_NOT_INITIALIZED";
    case ESP_ERR_NVS_NOT_FOUND: return "ESP_ERR_NVS_NOT_FOUND";
    case ESP_ERR_NVS_INVALID_LENGTH: return "ESP_ERR_NVS_INVALID_LENGTH";
    case ESP_ERR_NVS_NO_FREE_PAGES: return "ESP_ERR_NVS_NO_FREE_PAGES";
    case ESP_ERR_NVS_NEW_VERSION_FOUND: return "ESP_ERR_NVS_NEW_VERSION_FOUND";
    default: return "UNKNOWN ERROR";
  }
}

void sim_log(char level, const char* tag, const char* format, ...) {
  static std::mutex lock;
  std::lock_guard<std::mutex> guard(lock);
  std::fprintf(stderr, "%c (%lld) %s: ", level,
               static_cast<long long>(esp_timer_get_time() / 1000), tag);
  va_list args;
  va_start(args, format);
  std::vfprintf(stderr, format, args);
  va_end(args);
  std::fputc('\n', stderr);
}

int64_t esp_timer_get_time() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now() - gStart)
      .count();
}

uint32_t esp_cpu_get_cycle_count() {
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                      std::chrono::steady_clock::now() - gStart)
                      .count();
  return static_cast<uint32_t>(static_cast<uint64_t>(ns) * 240 / 1000);
}

esp_reset_reason_t esp_reset_reason() {
  return sim::config().restarted ? ESP_RST_SW : ESP_RST_POWERON;
}

void esp_restart() { sim::restart(); }

// The desktop's heap can't stand for the board's, so these are figures like the board's:
// Bay Mud and Sistra with their audio engines in, Workshop Cardputer with room for WiFi,
// which it checks for before starting it.
namespace {
bool roomy() { return sim::config().firmware == "cards"; }
}  // namespace
uint32_t esp_get_free_heap_size() { return (roomy() ? 160 : 97) * 1024; }
uint32_t esp_get_minimum_free_heap_size() { return (roomy() ? 140 : 88) * 1024; }
size_t heap_caps_get_free_size(uint32_t) { return esp_get_free_heap_size(); }
size_t heap_caps_get_largest_free_block(uint32_t) { return (roomy() ? 96 : 64) * 1024; }

// ---- NVS ----

esp_err_t nvs_flash_init() {
  makeDirs(sim::config().flashDir + "/nvs");
  return ESP_OK;
}

esp_err_t nvs_flash_erase() {
  removeTree(sim::config().flashDir + "/nvs");
  return ESP_OK;
}

esp_err_t nvs_open(const char* name, nvs_open_mode_t mode, nvs_handle_t* out) {
  const std::string dir = sim::config().flashDir + "/nvs/" + name;
  struct stat st;
  if (::stat(dir.c_str(), &st) != 0) {
    if (mode == NVS_READONLY) return ESP_ERR_NVS_NOT_FOUND;
    makeDirs(dir);
  }
  std::lock_guard<std::mutex> lock(gNvsLock);
  *out = gNextHandle++;
  gNvsHandles[*out] = dir;
  return ESP_OK;
}

void nvs_close(nvs_handle_t handle) {
  std::lock_guard<std::mutex> lock(gNvsLock);
  gNvsHandles.erase(handle);
}

esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }

esp_err_t nvs_get_blob(nvs_handle_t handle, const char* key, void* out, size_t* length) {
  std::vector<uint8_t> data;
  if (!readWhole(nvsPath(handle, key), data)) return ESP_ERR_NVS_NOT_FOUND;
  if (!out) {
    *length = data.size();
    return ESP_OK;
  }
  if (*length < data.size()) return ESP_ERR_NVS_INVALID_LENGTH;
  std::memcpy(out, data.data(), data.size());
  *length = data.size();
  return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, size_t length) {
  const std::string path = nvsPath(handle, key);
  if (path.empty()) return ESP_ERR_INVALID_ARG;
  return writeWhole(path, value, length) ? ESP_OK : ESP_FAIL;
}

esp_err_t nvs_get_str(nvs_handle_t handle, const char* key, char* out, size_t* length) {
  std::vector<uint8_t> data;
  if (!readWhole(nvsPath(handle, key), data)) return ESP_ERR_NVS_NOT_FOUND;
  data.push_back(0);
  if (!out) {
    *length = data.size();
    return ESP_OK;
  }
  if (*length < data.size()) return ESP_ERR_NVS_INVALID_LENGTH;
  std::memcpy(out, data.data(), data.size());
  *length = data.size();
  return ESP_OK;
}

esp_err_t nvs_set_str(nvs_handle_t handle, const char* key, const char* value) {
  return nvs_set_blob(handle, key, value, std::strlen(value));
}

// Integers as little-endian blobs of their own size.
esp_err_t nvs_get_u8(nvs_handle_t handle, const char* key, uint8_t* out) {
  size_t length = sizeof(*out);
  return nvs_get_blob(handle, key, out, &length);
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char* key, uint8_t value) {
  return nvs_set_blob(handle, key, &value, sizeof(value));
}

esp_err_t nvs_get_u32(nvs_handle_t handle, const char* key, uint32_t* out) {
  size_t length = sizeof(*out);
  return nvs_get_blob(handle, key, out, &length);
}

esp_err_t nvs_set_u32(nvs_handle_t handle, const char* key, uint32_t value) {
  return nvs_set_blob(handle, key, &value, sizeof(value));
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char* key) {
  return ::unlink(nvsPath(handle, key).c_str()) == 0 ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}

// ---- LittleFS ----

esp_err_t esp_vfs_littlefs_register(const esp_vfs_littlefs_conf_t* conf) {
  const std::string dir = sim::config().flashDir + "/" + conf->partition_label;
  makeDirs(dir);
  sim::mount(conf->base_path, dir);
  size_t size = 0;
  for (const Partition& p : partitions()) {
    if (std::strcmp(p.info.label, conf->partition_label) == 0) size = p.info.size;
  }
  if (size == 0) return ESP_ERR_NOT_FOUND;
  littlefsSizes()[conf->partition_label] = size;
  return ESP_OK;
}

esp_err_t esp_littlefs_info(const char* label, size_t* total, size_t* used) {
  auto it = littlefsSizes().find(label);
  if (it == littlefsSizes().end()) return ESP_ERR_INVALID_STATE;
  if (total) *total = it->second;
  // LittleFS keeps a couple of blocks for itself.
  if (used) *used = 8192 + folderBytes(sim::config().flashDir + "/" + label);
  return ESP_OK;
}

// ---- Partitions ----

const esp_partition_t* esp_partition_find_first(esp_partition_type_t type,
                                                esp_partition_subtype_t subtype,
                                                const char* label) {
  for (Partition& p : partitions()) {
    if (p.info.type != type) continue;
    if (subtype != ESP_PARTITION_SUBTYPE_ANY && p.info.subtype != subtype) continue;
    if (label && std::strcmp(label, p.info.label) != 0) continue;
    return &p.info;
  }
  return nullptr;
}

esp_err_t esp_partition_read(const esp_partition_t* info, size_t offset, void* out, size_t size) {
  std::lock_guard<std::mutex> lock(gPartitionLock);
  Partition* p = findPartition(info);
  if (!p || !inRange(*p, offset, size)) return ESP_ERR_INVALID_ARG;
  if (!loadPartition(*p)) return ESP_FAIL;
  std::memcpy(out, p->image.data() + offset, size);
  return ESP_OK;
}

esp_err_t esp_partition_write(const esp_partition_t* info, size_t offset, const void* data,
                              size_t size) {
  std::lock_guard<std::mutex> lock(gPartitionLock);
  Partition* p = findPartition(info);
  if (!p || !inRange(*p, offset, size)) return ESP_ERR_INVALID_ARG;
  if (!loadPartition(*p)) return ESP_FAIL;
  // NOR flash only clears bits, so a write over unerased flash ANDs, as on the board.
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) p->image[offset + i] &= bytes[i];
  return store(*p, offset, size) ? ESP_OK : ESP_FAIL;
}

esp_err_t esp_partition_erase_range(const esp_partition_t* info, size_t offset, size_t size) {
  std::lock_guard<std::mutex> lock(gPartitionLock);
  Partition* p = findPartition(info);
  if (!p || !inRange(*p, offset, size) || offset % 4096 || size % 4096) return ESP_ERR_INVALID_ARG;
  if (!loadPartition(*p)) return ESP_FAIL;
  std::memset(p->image.data() + offset, 0xFF, size);
  return store(*p, offset, size) ? ESP_OK : ESP_FAIL;
}

esp_err_t esp_partition_mmap(const esp_partition_t* info, size_t offset, size_t size,
                             esp_partition_mmap_memory_t, const void** out,
                             esp_partition_mmap_handle_t* handle) {
  std::lock_guard<std::mutex> lock(gPartitionLock);
  Partition* p = findPartition(info);
  if (!p || !inRange(*p, offset, size)) return ESP_ERR_INVALID_ARG;
  if (!loadPartition(*p)) return ESP_FAIL;
  // Writes change the image in place, so the mapping sees them, as the board's cache flush
  // makes it.
  *out = p->image.data() + offset;
  if (handle) *handle = 1;
  return ESP_OK;
}

void esp_partition_munmap(esp_partition_mmap_handle_t) {}
