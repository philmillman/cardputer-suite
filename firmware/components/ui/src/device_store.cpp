#include "ui/device_store.h"

#include <dirent.h>
#include <strings.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

namespace ui {

int FolderDeviceStore::scan(const char* root) {
  std::snprintf(root_, sizeof(root_), "%s", root);
  count_ = 0;
  names_.reset();
  char path[96];
  std::snprintf(path, sizeof(path), "%s/devices", root_);
  DIR* dir = opendir(path);
  if (!dir) return 0;
  names_.reset(new (std::nothrow) Name[kMaxDevices]);
  if (!names_) {
    closedir(dir);
    return 0;
  }
  while (dirent* entry = readdir(dir)) {
    const char* name = entry->d_name;
    const size_t len = std::strlen(name);
    // Skips macOS's "._" files, which a card written from a Mac is full of.
    if (len < 5 || len - 4 > static_cast<size_t>(kNameLength) || name[0] == '.') continue;
    if (strcasecmp(name + len - 4, ".csv") != 0) continue;
    if (count_ == kMaxDevices) break;
    std::snprintf(names_[count_].text, sizeof(names_[0].text), "%.*s",
                  static_cast<int>(len - 4), name);
    ++count_;
  }
  closedir(dir);
  // Name order, so the list looks the same every time.
  std::sort(names_.get(), names_.get() + count_, [](const Name& a, const Name& b) {
    return strcasecmp(a.text, b.text) < 0;
  });
  return count_;
}

const char* FolderDeviceStore::deviceName(int index) const {
  return (index >= 0 && index < count_) ? names_[index].text : "";
}

int FolderDeviceStore::readFile(const char* path, std::unique_ptr<char[]>& out) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return -1;
  // Only as much heap as the file needs: on the board this runs while the engines are up.
  long size = -1;
  if (std::fseek(f, 0, SEEK_END) == 0) size = std::ftell(f);
  std::rewind(f);
  int n = -1;
  if (size >= 0) {
    const int capacity = static_cast<int>(std::min<long>(size, kMaxFileBytes));
    out.reset(new (std::nothrow) char[capacity > 0 ? capacity : 1]);
    if (out) n = static_cast<int>(std::fread(out.get(), 1, static_cast<size_t>(capacity), f));
  }
  std::fclose(f);
  return n;
}

bool FolderDeviceStore::readDevice(int index, DeviceMap& out, int* errorLine) {
  out.clear();
  if (errorLine) *errorLine = 0;
  if (index < 0 || index >= count_) return false;
  char path[160];
  std::snprintf(path, sizeof(path), "%s/devices/%s.csv", root_, names_[index].text);
  std::unique_ptr<char[]> text;
  const int n = readFile(path, text);
  if (n <= 0) return false;
  return parseDeviceCsv(text.get(), n, out, errorLine);
}

bool FolderDeviceStore::readSetups(int index, const DeviceMap& device, SetupFile& out,
                                   int* errorLine) {
  out.count = 0;
  out.channel = -1;
  if (errorLine) *errorLine = 0;
  if (index < 0 || index >= count_) return false;
  char path[160];
  std::snprintf(path, sizeof(path), "%s/setups/%s.txt", root_, names_[index].text);
  std::unique_ptr<char[]> text;
  const int n = readFile(path, text);
  if (n < 0) return false;
  parseSetups(text.get(), n, device, out, errorLine);
  return true;
}

int FolderDeviceStore::check(char* error, int size) {
  if (error && size > 0) error[0] = '\0';
  std::unique_ptr<DeviceMap> map(new (std::nothrow) DeviceMap);
  std::unique_ptr<SetupFile> setups(new (std::nothrow) SetupFile);
  if (!map || !setups) return 0;
  int problems = 0;
  auto report = [&](int index, const char* ext, int line) {
    ++problems;
    if (!error || error[0]) return;
    if (line > 0) {
      std::snprintf(error, static_cast<size_t>(size), "%s.%s: line %d", deviceName(index), ext,
                    line);
    } else {
      std::snprintf(error, static_cast<size_t>(size), "%s.%s: unreadable", deviceName(index), ext);
    }
  };
  for (int i = 0; i < count_; ++i) {
    int line = 0;
    const bool ok = readDevice(i, *map, &line);
    if (!ok || line) report(i, "csv", line);
    if (!ok) continue;
    if (readSetups(i, *map, *setups, &line) && line) report(i, "txt", line);
  }
  return problems;
}

}  // namespace ui
