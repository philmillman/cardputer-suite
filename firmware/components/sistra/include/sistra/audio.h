#pragma once
#include <cstdint>

namespace sistra {

// The codec runs at 32kHz, and the audio task makes 64 frames at a time (2ms).
constexpr int kSampleRate = 32000;
constexpr int kBlockFrames = 64;
constexpr int kTracks = 16;

// Samples live under this folder on the SD card. Paths in projects and the pool are
// relative to it.
constexpr const char* kSamplesFolder = "/samples";
constexpr int kPathLength = 64;  // a relative path, with its terminator

// FNV-1a, for matching a file on the SD card to its copy in the pool.
inline uint32_t hashText(const char* text) {
  uint32_t h = 2166136261u;
  for (; *text; ++text) {
    h ^= static_cast<uint8_t>(*text);
    h *= 16777619u;
  }
  return h;
}

uint32_t crc32(const void* data, uint32_t length, uint32_t crc = 0);

}  // namespace sistra
