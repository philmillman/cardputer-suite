#pragma once
// A mono 16-bit WAV at 32kHz, the codec's own rate.
#include <cstdint>
#include <cstdio>
#include <vector>

inline bool writeWav32k(const char* path, const std::vector<int16_t>& samples) {
  FILE* f = std::fopen(path, "wb");
  if (!f) return false;
  const auto put16 = [f](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  const auto put32 = [f](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  const uint32_t bytes = static_cast<uint32_t>(samples.size() * 2);
  std::fwrite("RIFF", 1, 4, f);
  put32(36 + bytes);
  std::fwrite("WAVEfmt ", 1, 8, f);
  put32(16);
  put16(1);  // PCM
  put16(1);  // mono
  put32(32000);
  put32(64000);
  put16(2);
  put16(16);
  std::fwrite("data", 1, 4, f);
  put32(bytes);
  std::fwrite(samples.data(), 2, samples.size(), f);
  return std::fclose(f) == 0;
}
