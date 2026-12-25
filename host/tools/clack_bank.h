#pragma once
// Clackputer's own samples on a desktop: the file the firmware embeds, read from the repo.
#include <cstdint>
#include <cstdio>
#include <vector>

#include "clack/samples.h"

// The file's bytes, 4-byte aligned; empty if it can't be read. Run from host/.
inline const std::vector<uint32_t>& clackSampleFile() {
  static const std::vector<uint32_t> words = [] {
    std::vector<uint32_t> out;
    FILE* f = std::fopen("../firmware/components/clack/assets/samples.bin", "rb");
    if (!f) return out;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize((static_cast<size_t>(size) + 3) / 4);
    if (std::fread(out.data(), 1, static_cast<size_t>(size), f) != static_cast<size_t>(size)) out.clear();
    std::fclose(f);
    return out;
  }();
  return words;
}

inline const clack::SampleBank& clackBank() {
  static const clack::SampleBank bank = [] {
    clack::SampleBank b;
    const std::vector<uint32_t>& file = clackSampleFile();
    if (!b.attach(reinterpret_cast<const uint8_t*>(file.data()),
                  static_cast<uint32_t>(file.size() * 4))) {
      std::printf("clack: the sample file can't be read; run from host/\n");
    }
    return b;
  }();
  return bank;
}
