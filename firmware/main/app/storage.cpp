#include "storage.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "esp_littlefs.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace app {
namespace {

constexpr const char* kNamespace = "baymud";
constexpr const char* kSettingsKey = "settings";
constexpr const char* kDataPartition = "storage";

esp_err_t gDataError = ESP_ERR_INVALID_STATE;

}  // namespace

esp_err_t settingsBegin() {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    err = nvs_flash_init();
  }
  return err;
}

ui::Settings loadSettings() {
  ui::Settings settings;
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) return settings;
  uint8_t blob[32];
  size_t size = sizeof(blob);
  if (nvs_get_blob(handle, kSettingsKey, blob, &size) == ESP_OK) {
    ui::decodeSettings(blob, static_cast<int>(size), settings);
  }
  nvs_close(handle);
  return settings;
}

esp_err_t saveSettings(const ui::Settings& settings) {
  uint8_t blob[ui::kSettingsBlobSize];
  const int size = ui::encodeSettings(settings, blob, sizeof(blob));
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err != ESP_OK) return err;
  err = nvs_set_blob(handle, kSettingsKey, blob, static_cast<size_t>(size));
  if (err == ESP_OK) err = nvs_commit(handle);
  nvs_close(handle);
  return err;
}

int loadBlob(const char* key, uint8_t* out, int capacity) {
  nvs_handle_t handle;
  if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) return -1;
  size_t size = static_cast<size_t>(capacity);
  const esp_err_t err = nvs_get_blob(handle, key, out, &size);
  nvs_close(handle);
  return err == ESP_OK ? static_cast<int>(size) : -1;
}

esp_err_t saveBlob(const char* key, const uint8_t* data, int size) {
  nvs_handle_t handle;
  esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &handle);
  if (err != ESP_OK) return err;
  err = nvs_set_blob(handle, key, data, static_cast<size_t>(size));
  if (err == ESP_OK) err = nvs_commit(handle);
  nvs_close(handle);
  return err;
}

int loadFile(const char* name, uint8_t* out, int capacity) {
  if (gDataError != ESP_OK) return -1;
  char path[64];
  std::snprintf(path, sizeof(path), "%s/%s", kDataMountPoint, name);
  FILE* f = std::fopen(path, "rb");
  if (!f) {
    // A save cut off between its two steps leaves only the new file.
    char temp[68];
    std::snprintf(temp, sizeof(temp), "%s.new", path);
    f = std::fopen(temp, "rb");
  }
  if (!f) return -1;
  const size_t n = std::fread(out, 1, static_cast<size_t>(capacity), f);
  std::fclose(f);
  return static_cast<int>(n);
}

int dataFileSize(const char* name) {
  if (gDataError != ESP_OK) return -1;
  char path[64];
  std::snprintf(path, sizeof(path), "%s/%s", kDataMountPoint, name);
  struct stat st;
  if (stat(path, &st) == 0) return static_cast<int>(st.st_size);
  char temp[68];
  std::snprintf(temp, sizeof(temp), "%s.new", path);
  return stat(temp, &st) == 0 ? static_cast<int>(st.st_size) : -1;
}

esp_err_t saveFile(const char* name, const uint8_t* data, int size) {
  if (gDataError != ESP_OK) return gDataError;
  char path[64];
  char temp[68];
  std::snprintf(path, sizeof(path), "%s/%s", kDataMountPoint, name);
  std::snprintf(temp, sizeof(temp), "%s.new", path);
  FILE* f = std::fopen(temp, "wb");
  if (!f) return ESP_FAIL;
  const bool ok = std::fwrite(data, 1, static_cast<size_t>(size), f) == static_cast<size_t>(size);
  std::fclose(f);
  if (!ok) return ESP_FAIL;
  // LittleFS renames over an existing file in one step. If this VFS won't, fall back to
  // removing it first, which loadFile covers.
  if (std::rename(temp, path) == 0) return ESP_OK;
  std::remove(path);
  return std::rename(temp, path) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t removeFile(const char* name) {
  if (gDataError != ESP_OK) return gDataError;
  char path[64];
  char temp[68];
  std::snprintf(path, sizeof(path), "%s/%s", kDataMountPoint, name);
  std::snprintf(temp, sizeof(temp), "%s.new", path);
  // First what a save cut off may have left, or loadFile would find it.
  const bool hadTemp = std::remove(temp) == 0;
  return std::remove(path) == 0 || hadTemp ? ESP_OK : ESP_FAIL;
}

esp_err_t dataBegin() {
  esp_vfs_littlefs_conf_t conf = {};
  conf.base_path = kDataMountPoint;
  conf.partition_label = kDataPartition;
  conf.format_if_mount_failed = true;  // internal flash, so nothing of the user's is lost
  gDataError = esp_vfs_littlefs_register(&conf);
  return gDataError;
}

void describeData(char* out, size_t size) {
  if (gDataError != ESP_OK) {
    std::snprintf(out, size, "%s", esp_err_to_name(gDataError));
    return;
  }
  size_t total = 0;
  size_t used = 0;
  if (esp_littlefs_info(kDataPartition, &total, &used) != ESP_OK) {
    std::snprintf(out, size, "unreadable");
    return;
  }
  std::snprintf(out, size, "%uK of %uK used", static_cast<unsigned>(used / 1024),
                static_cast<unsigned>(total / 1024));
}

int loadProfiles(ui::ProfileLibrary& library, char* error, size_t errorSize) {
  if (error && errorSize) error[0] = '\0';
  constexpr int kMaxFiles = ui::kMaxProfiles;
  constexpr int kMaxFileBytes = 4096;
  // Only needed once, at start-up, so these come from the heap rather than static RAM.
  struct Name {
    char text[64];
  };
  std::vector<Name> names(kMaxFiles);
  int count = 0;
  DIR* dir = opendir("/sd/profiles");
  if (!dir) return 0;
  while (dirent* entry = readdir(dir)) {
    const size_t len = std::strlen(entry->d_name);
    if (len < 5 || len >= sizeof(names[0].text)) continue;
    const char* ext = entry->d_name + len - 4;
    if (strcasecmp(ext, ".txt") != 0) continue;
    if (count == kMaxFiles) break;
    std::snprintf(names[count++].text, sizeof(names[0].text), "%s", entry->d_name);
  }
  closedir(dir);
  // Name order, so a track's or slot's profile index stays the same between starts.
  int order[kMaxFiles];
  for (int i = 0; i < count; ++i) order[i] = i;
  std::sort(order, order + count,
            [&](int a, int b) { return strcasecmp(names[a].text, names[b].text) < 0; });

  std::vector<char> text(kMaxFileBytes);
  int loaded = 0;
  for (int k = 0; k < count; ++k) {
    const int i = order[k];
    char path[80];
    std::snprintf(path, sizeof(path), "/sd/profiles/%s", names[i].text);
    FILE* f = std::fopen(path, "rb");
    if (!f) continue;
    const int n = static_cast<int>(std::fread(text.data(), 1, text.size(), f));
    std::fclose(f);
    ui::Profile profile;
    int badLine = 0;
    const bool ok = ui::parseProfile(text.data(), n, profile, &badLine);
    if (ok && library.add(profile)) ++loaded;
    if (error && error[0] == '\0' && (!ok || badLine)) {
      if (!ok) {
        std::snprintf(error, errorSize, "%s: no name", names[i].text);
      } else {
        std::snprintf(error, errorSize, "%s: line %d", names[i].text, badLine);
      }
    }
  }
  return loaded;
}

}  // namespace app
