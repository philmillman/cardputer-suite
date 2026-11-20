#pragma once
#include <cstdint>
#include <cstdio>

#include "esp_partition.h"
#include "sistra/backend.h"
#include "sistra/pool.h"
#include "sistra/wav.h"

namespace sistra_fw {

// The `samples` partition, memory-mapped whole so voices read samples as if they were in
// RAM. Erasing and writing it stall the flash cache, and with it every task running from
// flash, so the worker only does that with the audio paused.
class PartitionPool : public sistra::PoolStorage {
 public:
  esp_err_t begin();
  uint32_t size() const override { return size_; }
  const uint8_t* data() const override { return data_; }
  bool erase(uint32_t offset, uint32_t length) override;
  bool write(uint32_t offset, const void* data, uint32_t length) override;

 private:
  const esp_partition_t* partition_ = nullptr;
  const uint8_t* data_ = nullptr;
  esp_partition_mmap_handle_t handle_ = 0;
  uint32_t size_ = 0;
};

// A file on the SD card, read in pieces.
class SdFile : public sistra::ByteSource {
 public:
  ~SdFile() override { close(); }
  bool open(const char* path);
  void close();
  uint32_t size() const override { return size_; }
  bool read(uint32_t offset, void* out, uint32_t length) override;

 private:
  FILE* file_ = nullptr;
  uint32_t size_ = 0;
  uint32_t at_ = 0;
};

// The full path on the card of a path under /samples.
void samplePath(const char* relative, char* out, int size);
// Lists a folder under /samples.
int listSampleFolder(const char* relative, sistra::FileInfo* out, int max);
// Size and modification time of a file under /samples; false if it's not there.
bool statSample(const char* relative, uint32_t& size, uint32_t& time);

// The next free rec-NNN.wav under /samples/rec, as a path under /samples, making the
// folder if it isn't there. False when they're all taken.
bool nextRecordingPath(char* out, int size);

// Projects: `name` "" is the working copy. See sistra::Backend.
int listProjectFiles(sistra::FileInfo* out, int max);
int readProjectFile(const char* name, uint8_t* out, int capacity);
bool writeProjectFile(const char* name, const uint8_t* data, int size);

}  // namespace sistra_fw
