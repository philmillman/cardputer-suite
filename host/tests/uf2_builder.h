#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "cards/uf2.h"

// Builds UF2 files in memory for tests.
namespace uf2test {

// Bytes that differ by position and seed, so a misplaced page shows up.
inline std::vector<uint8_t> pattern(uint32_t size, uint32_t seed) {
  std::vector<uint8_t> out(size);
  for (uint32_t i = 0; i < size; ++i) {
    out[i] = static_cast<uint8_t>((i * 7 + (i >> 8) * 13 + seed * 31 + 5) & 0xFF);
  }
  return out;
}

inline void put32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

class Uf2File {
 public:
  // One 256-byte page for `address`.
  Uf2File& page(uint32_t address, const uint8_t* data) {
    Entry e;
    e.address = address;
    e.skipped = false;
    e.part = part_;
    e.family = family_;
    std::memcpy(e.data.data(), data, e.data.size());
    entries_.push_back(e);
    return *this;
  }

  // Pages covering `bytes` from `address` on. The last page is padded with zeros.
  Uf2File& image(uint32_t address, const std::vector<uint8_t>& bytes) {
    for (size_t at = 0; at < bytes.size(); at += cards::kUf2PayloadBytes) {
      uint8_t buf[cards::kUf2PayloadBytes] = {};
      const size_t n = bytes.size() - at < sizeof(buf) ? bytes.size() - at : sizeof(buf);
      std::memcpy(buf, bytes.data() + at, n);
      page(address + static_cast<uint32_t>(at), buf);
    }
    return *this;
  }

  // Starts another UF2 joined on the end, numbered from 0 again. Its pages are for
  // `family`.
  Uf2File& part(uint32_t family = cards::kUf2FamilyRp2040) {
    ++part_;
    family_ = family;
    return *this;
  }

  // A block flagged not-main-flash, which a reader skips.
  Uf2File& skipped() {
    Entry e;
    e.address = 0x20000000;
    e.skipped = true;
    e.part = part_;
    e.family = family_;
    e.data.fill(0xAA);
    entries_.push_back(e);
    return *this;
  }

  // The file, with each part's block numbers and counts filled in, flag 0x2000 and the
  // part's family.
  std::vector<uint8_t> bytes() const {
    std::vector<uint8_t> out(entries_.size() * cards::kUf2BlockBytes, 0);
    for (size_t i = 0; i < entries_.size(); ++i) {
      uint8_t* b = out.data() + i * cards::kUf2BlockBytes;
      const Entry& e = entries_[i];
      uint32_t number = 0;
      uint32_t count = 0;
      for (size_t j = 0; j < entries_.size(); ++j) {
        if (entries_[j].part != e.part) continue;
        if (j < i) ++number;
        ++count;
      }
      put32(b, cards::kUf2Magic0);
      put32(b + 4, cards::kUf2Magic1);
      put32(b + 8, cards::kUf2FlagFamily | (e.skipped ? cards::kUf2FlagNotMainFlash : 0));
      put32(b + 12, e.address);
      put32(b + 16, cards::kUf2PayloadBytes);
      put32(b + 20, number);
      put32(b + 24, count);
      put32(b + 28, e.family);
      std::memcpy(b + 32, e.data.data(), e.data.size());
      put32(b + 508, cards::kUf2MagicEnd);
    }
    return out;
  }

 private:
  struct Entry {
    uint32_t address = 0;
    bool skipped = false;
    int part = 0;
    uint32_t family = cards::kUf2FamilyRp2040;
    std::array<uint8_t, cards::kUf2PayloadBytes> data{};
  };
  std::vector<Entry> entries_;
  int part_ = 0;
  uint32_t family_ = cards::kUf2FamilyRp2040;
};

// Little-endian u32 at a block's field, for tests that damage a file on purpose.
inline void poke32(std::vector<uint8_t>& file, uint32_t block, uint32_t offset, uint32_t value) {
  put32(file.data() + static_cast<size_t>(block) * cards::kUf2BlockBytes + offset, value);
}

}  // namespace uf2test
