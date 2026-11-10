#pragma once
#include <memory>

#include "ui/device_map.h"
#include "ui/setups.h"

namespace ui {

// The device charts and setups on the SD card:
//   <root>/devices/<name>.csv   a pencilresearch/midi chart
//   <root>/setups/<name>.txt    its ready-made LFO setups, optional
// Files are only read when needed, into the heap, so nothing here costs static RAM.
class DeviceStore {
 public:
  virtual ~DeviceStore() = default;
  virtual int deviceCount() const = 0;
  // The file name without ".csv", e.g. "Hologram Microcosm".
  virtual const char* deviceName(int index) const = 0;
  virtual bool readDevice(int index, DeviceMap& out, int* errorLine = nullptr) = 0;
  // Reads and parses the device's setups against its chart. False when it has none.
  virtual bool readSetups(int index, const DeviceMap& device, SetupFile& out,
                          int* errorLine = nullptr) = 0;
};

// A DeviceStore over a folder, through stdio and dirent, which work the same on the board
// (under /sd) and on a desktop.
class FolderDeviceStore : public DeviceStore {
 public:
  static constexpr int kMaxDevices = 32;
  static constexpr int kMaxFileBytes = 16384;
  static constexpr int kNameLength = 47;

  // Lists <root>/devices/*.csv in name order, up to kMaxDevices. A missing folder gives
  // none. Returns the count.
  int scan(const char* root);
  int deviceCount() const override { return count_; }
  const char* deviceName(int index) const override;
  bool readDevice(int index, DeviceMap& out, int* errorLine = nullptr) override;
  bool readSetups(int index, const DeviceMap& device, SetupFile& out,
                  int* errorLine = nullptr) override;

  // Reads every chart and setups file, for start-up. Writes the first problem, like
  // "Hologram Microcosm.txt: line 4", to `error`. Returns the number of problems.
  int check(char* error, int size);

 private:
  struct Name {
    char text[kNameLength + 1];
  };
  // Reads a whole file into a heap buffer. Returns its size, or -1.
  int readFile(const char* path, std::unique_ptr<char[]>& out);

  char root_[48] = "";
  std::unique_ptr<Name[]> names_;
  int count_ = 0;
};

}  // namespace ui
