#pragma once
// The sample pool's flash, in memory, behaving like NOR flash: erasing sets bytes to 0xFF
// and writing can only clear bits. It counts erases per sector, for the wear tests.
#include <cstdint>
#include <cstring>
#include <vector>

#include "sistra/pool.h"
#include "sistra/wav.h"

class RamPoolStorage : public sistra::PoolStorage {
 public:
  explicit RamPoolStorage(uint32_t bytes)
      : bytes_(bytes, 0xFF), erases_(bytes / kSector, 0) {}

  uint32_t size() const override { return static_cast<uint32_t>(bytes_.size()); }
  const uint8_t* data() const override { return bytes_.data(); }
  bool erase(uint32_t offset, uint32_t length) override {
    if (offset % kSector || length % kSector || offset + length > size()) return false;
    std::memset(&bytes_[offset], 0xFF, length);
    for (uint32_t s = offset / kSector; s < (offset + length) / kSector; ++s) ++erases_[s];
    ++eraseCalls;
    return true;
  }
  bool write(uint32_t offset, const void* data, uint32_t length) override {
    if (offset + length > size()) return false;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (uint32_t i = 0; i < length; ++i) bytes_[offset + i] &= p[i];
    return true;
  }

  uint8_t* raw() { return bytes_.data(); }
  uint32_t erasesOf(uint32_t sector) const { return erases_[sector]; }
  uint32_t maxErases(uint32_t fromSector) const {
    uint32_t m = 0;
    for (uint32_t s = fromSector; s < erases_.size(); ++s) m = erases_[s] > m ? erases_[s] : m;
    return m;
  }
  uint32_t minErases(uint32_t fromSector) const {
    uint32_t m = 0xFFFFFFFFu;
    for (uint32_t s = fromSector; s < erases_.size(); ++s) m = erases_[s] < m ? erases_[s] : m;
    return m;
  }
  int eraseCalls = 0;

 private:
  std::vector<uint8_t> bytes_;
  std::vector<uint32_t> erases_;
};

// A file's bytes in memory.
class MemorySource : public sistra::ByteSource {
 public:
  explicit MemorySource(std::vector<uint8_t> bytes) : bytes_(std::move(bytes)) {}
  uint32_t size() const override { return static_cast<uint32_t>(bytes_.size()); }
  bool read(uint32_t offset, void* out, uint32_t length) override {
    if (offset + length > bytes_.size()) return false;
    std::memcpy(out, &bytes_[offset], length);
    return true;
  }
  const std::vector<uint8_t>& bytes() const { return bytes_; }

 private:
  std::vector<uint8_t> bytes_;
};
