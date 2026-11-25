#pragma once
#include <cstdint>

namespace sistra {

// The codec runs at 32kHz, and the audio task makes 64 frames at a time (2ms).
constexpr int kSampleRate = 32000;
constexpr int kBlockFrames = 64;
constexpr int kTracks = 16;

// How a sample can be kept in the pool: 16-bit at 32kHz, the codec's own and the best
// sound, then 24kHz and 16kHz, which fit a third more and twice as much, keeping nothing
// over 12kHz and 8kHz; or IMA ADPCM at 32kHz, which fits four times as much with some hiss
// (sistra/adpcm.h). Voices play any of them at the codec's rate.
//
// Projects and the pool keep which as one number, the "rate": the rate in Hz, with
// kAdpcmBit set for ADPCM. The rates are all under it.
constexpr uint16_t kAdpcmBit = 0x8000;
constexpr uint16_t kPoolRates[] = {32000, 24000, 16000, 32000 | kAdpcmBit};
constexpr uint16_t poolHz(uint32_t rate) { return static_cast<uint16_t>(rate & ~kAdpcmBit); }
constexpr bool poolAdpcm(uint32_t rate) { return (rate & kAdpcmBit) != 0; }
inline bool isPoolRate(uint32_t rate) {
  for (uint16_t r : kPoolRates) {
    if (r == rate) return true;
  }
  return false;
}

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
