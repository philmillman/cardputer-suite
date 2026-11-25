#pragma once
#include <cstdint>

#include "sistra/pool.h"
#include "sistra/wav.h"

namespace sistra {

enum class ImportResult : uint8_t { Ok, AlreadyThere, BadFile, TooLong, NoRoom, FlashError };
const char* importResultText(ImportResult result);

// The longest one sample can be, so one file can't fill the whole pool by accident.
constexpr uint32_t kMaxSampleSeconds = 60;

// Copies one WAV file into the pool, converted to mono and kept as `rate` says, one of
// kPoolRates.
// Its buffers are members, so it can live in a task's static memory.
class Importer {
 public:
  // `entry` gives the path hash, size, time and name; the rest is filled in. Leaves the
  // samples in `inUse` alone. `progress`, if given, is called now and then with 0..1.
  ImportResult run(ByteSource& file, Pool& pool, const PoolEntry& entry, uint16_t rate,
                   Pool::InUse inUse, void* context, void (*progress)(float, void*) = nullptr,
                   void* progressContext = nullptr, int* index = nullptr);

 private:
  static constexpr int kInBytes = 2048;
  static constexpr int kOutFrames = 2048;
  uint8_t in_[kInBytes];
  int16_t out_[kOutFrames];
  WavConverter converter_;
};

// The name for a cropped copy of `path` (under kSamplesFolder), beside it: "drums/kick.wav"
// gives "drums/kick crop.wav", then "kick crop 2.wav" and on while `exists` says those are
// taken. A copy of a copy is named from the original. False when there's no free name, or
// it would be too long for a project.
bool cropPath(const char* path, char* out, int size, bool (*exists)(const char* path, void* context),
              void* context);

}  // namespace sistra
