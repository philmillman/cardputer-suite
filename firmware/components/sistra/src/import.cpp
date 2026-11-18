#include "sistra/import.h"

namespace sistra {

const char* importResultText(ImportResult result) {
  switch (result) {
    case ImportResult::Ok: return "loaded";
    case ImportResult::AlreadyThere: return "already loaded";
    case ImportResult::BadFile: return "can't read it";
    case ImportResult::TooLong: return "too long";
    case ImportResult::NoRoom: return "pool full";
    case ImportResult::FlashError: return "flash error";
  }
  return "?";
}

ImportResult Importer::run(ByteSource& file, Pool& pool, const PoolEntry& entry, uint16_t rate,
                           Pool::InUse inUse, void* context, void (*progress)(float, void*),
                           void* progressContext, int* index) {
  if (index) *index = -1;
  const int existing = pool.find(entry.pathHash, entry.fileSize, entry.fileTime, rate);
  if (existing >= 0) {
    if (index) *index = existing;
    return ImportResult::AlreadyThere;
  }
  WavInfo info;
  if (parseWav(file, info) != WavError::None) return ImportResult::BadFile;
  converter_.begin(info, rate);
  const uint32_t frames = converter_.outputFrames();
  if (frames == 0) return ImportResult::BadFile;
  if (frames > kMaxSampleSeconds * rate) return ImportResult::TooLong;

  PoolEntry e = entry;
  e.frames = frames;
  e.rate = rate;
  if (!pool.begin(e, inUse, context)) return ImportResult::NoRoom;

  // As many source frames per read as fit both buffers.
  const int stride = info.bytesPerFrame();
  int chunk = kInBytes / stride;
  while (chunk > 1 && converter_.maxOutput(chunk) > kOutFrames) chunk /= 2;
  if (chunk < 1) chunk = 1;

  uint32_t done = 0;
  uint32_t lastReport = 0;
  while (done < info.frames) {
    uint32_t want = info.frames - done;
    if (want > static_cast<uint32_t>(chunk)) want = static_cast<uint32_t>(chunk);
    if (!file.read(info.dataOffset + done * stride, in_, want * stride)) {
      pool.abort();
      return ImportResult::BadFile;
    }
    int made = converter_.process(in_, static_cast<int>(want), out_, kOutFrames);
    // Never more than was set aside for it.
    if (made > 0 && !pool.add(out_, static_cast<uint32_t>(made))) {
      pool.abort();
      return ImportResult::FlashError;
    }
    done += want;
    if (progress && done - lastReport >= info.frames / 16 + 1) {
      lastReport = done;
      progress(static_cast<float>(done) / static_cast<float>(info.frames), progressContext);
    }
  }
  int16_t last;
  if (converter_.finish(&last) == 1 && !pool.add(&last, 1)) {
    pool.abort();
    return ImportResult::FlashError;
  }
  const int added = pool.end();
  if (added < 0) return ImportResult::BadFile;
  if (index) *index = added;
  if (progress) progress(1.0f, progressContext);
  return ImportResult::Ok;
}

}  // namespace sistra
