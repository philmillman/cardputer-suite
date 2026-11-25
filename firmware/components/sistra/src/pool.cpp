#include "sistra/pool.h"

#include <cstddef>
#include <cstring>

#include "sistra/adpcm.h"
#include "sistra/audio.h"

namespace sistra {
namespace {

constexpr uint32_t kMagic = 0x4C504953u;  // "SIPL" in the bytes, low first
constexpr uint16_t kFormatVersion = 1;

uint32_t roundUp(uint32_t bytes) {
  return (bytes + PoolStorage::kSector - 1) / PoolStorage::kSector * PoolStorage::kSector;
}

uint32_t sampleBytes(uint32_t frames, uint16_t rate) {
  return poolAdpcm(rate) ? adpcm::bytesFor(frames) : frames * 2u;
}

uint32_t entryBytes(const PoolEntry& e) { return roundUp(sampleBytes(e.frames, e.rate)); }

}  // namespace

uint32_t crc32(const void* data, uint32_t length, uint32_t crc) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  for (uint32_t i = 0; i < length; ++i) {
    crc ^= p[i];
    for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

uint32_t Pool::headerCrc(const Header& header) const {
  return crc32(&header, offsetof(Header, crc));
}

bool Pool::readDirectory(uint32_t at, Header& header) const {
  if (storage_.size() < kDataStart + PoolStorage::kSector) return false;
  std::memcpy(&header, storage_.data() + at, sizeof(header));
  if (header.magic != kMagic || header.version != kFormatVersion || header.count > kMaxEntries) {
    return false;
  }
  uint32_t crc = headerCrc(header);
  crc = crc32(storage_.data() + at + sizeof(Header), header.count * sizeof(PoolEntry), crc);
  return crc == header.crc;
}

bool Pool::mount() {
  mounted_ = false;
  count_ = 0;
  generation_ = 0;
  cursor_ = kDataStart;
  dirty_ = false;
  writing_ = false;
  if (storage_.size() < kDataStart + PoolStorage::kSector) return false;

  Header a;
  Header b;
  const bool okA = readDirectory(0, a);
  const bool okB = readDirectory(kDirectoryBytes, b);
  const Header* use = nullptr;
  uint32_t at = 0;
  if (okA && (!okB || a.generation >= b.generation)) {
    use = &a;
  } else if (okB) {
    use = &b;
    at = kDirectoryBytes;
  }
  mounted_ = true;
  if (!use) {
    dirty_ = true;  // an empty pool, saved on the first commit
    return true;
  }
  generation_ = use->generation;
  cursor_ = use->cursor;
  const uint32_t end = storage_.size() / PoolStorage::kSector * PoolStorage::kSector;
  if (cursor_ < kDataStart || cursor_ >= end || cursor_ % PoolStorage::kSector) {
    cursor_ = kDataStart;
  }
  const PoolEntry* stored =
      reinterpret_cast<const PoolEntry*>(storage_.data() + at + sizeof(Header));
  for (int i = 0; i < use->count; ++i) {
    PoolEntry e;
    std::memcpy(&e, &stored[i], sizeof(e));
    e.name[sizeof(e.name) - 1] = '\0';
    // Anything that doesn't fit the area is dropped rather than trusted.
    const bool fits = e.offset >= kDataStart && e.offset % PoolStorage::kSector == 0 &&
                      e.frames > 0 && e.offset + entryBytes(e) <= end &&
                      isPoolRate(e.rate);
    if (!fits) {
      dirty_ = true;
      continue;
    }
    entries_[count_++] = e;
  }
  return true;
}

bool Pool::clear() {
  count_ = 0;
  cursor_ = kDataStart;
  dirty_ = true;
  writing_ = false;
  return commit();
}

int Pool::find(uint32_t pathHash, uint32_t fileSize, uint32_t fileTime, uint16_t rate) const {
  for (int i = 0; i < count_; ++i) {
    const PoolEntry& e = entries_[i];
    if (e.pathHash == pathHash && e.fileSize == fileSize && e.fileTime == fileTime &&
        e.rate == rate) {
      return i;
    }
  }
  return -1;
}

int Pool::findByHash(uint32_t pathHash) const {
  for (int i = 0; i < count_; ++i) {
    if (entries_[i].pathHash == pathHash) return i;
  }
  return -1;
}

int Pool::findPath(uint32_t pathHash, uint16_t rate) const {
  for (int i = count_ - 1; i >= 0; --i) {
    if (entries_[i].pathHash == pathHash && entries_[i].rate == rate) return i;
  }
  return -1;
}

const int16_t* Pool::frames(const PoolEntry& entry) const {
  return reinterpret_cast<const int16_t*>(storage_.data() + entry.offset);
}

const uint8_t* Pool::bytes(const PoolEntry& entry) const {
  return storage_.data() + entry.offset;
}

uint32_t Pool::capacityBytes() const {
  const uint32_t end = storage_.size() / PoolStorage::kSector * PoolStorage::kSector;
  return end > kDataStart ? end - kDataStart : 0;
}

uint32_t Pool::usedBytes() const {
  uint32_t used = 0;
  for (int i = 0; i < count_; ++i) used += entryBytes(entries_[i]);
  return used;
}

uint32_t Pool::bytesPerSecond(uint16_t rate) { return sampleBytes(poolHz(rate), rate); }

PoolSummary Pool::summary() const {
  PoolSummary s;
  s.mounted = mounted_;
  s.usedBytes = usedBytes();
  s.capacityBytes = capacityBytes();
  s.samples = count_;
  return s;
}

void Pool::removeAt(int index) {
  for (int i = index; i + 1 < count_; ++i) entries_[i] = entries_[i + 1];
  --count_;
  dirty_ = true;
}

bool Pool::overlapsUsed(uint32_t from, uint32_t to, InUse inUse, void* context,
                        uint32_t& skipTo) const {
  bool found = false;
  skipTo = from;
  for (int i = 0; i < count_; ++i) {
    const PoolEntry& e = entries_[i];
    const uint32_t eEnd = e.offset + entryBytes(e);
    if (e.offset >= to || eEnd <= from) continue;
    if (inUse && inUse(e, context)) {
      found = true;
      if (eEnd > skipTo) skipTo = eEnd;
    }
  }
  return found;
}

uint32_t Pool::allocate(uint32_t bytes, InUse inUse, void* context) {
  bytes = roundUp(bytes);
  const uint32_t end = storage_.size() / PoolStorage::kSector * PoolStorage::kSector;
  if (bytes == 0 || bytes > end - kDataStart) return 0;
  const uint32_t origin = cursor_;
  uint32_t start = cursor_;
  bool wrapped = false;
  for (;;) {
    if (wrapped && start >= origin && start != kDataStart) return 0;  // gone all the way round
    if (start + bytes > end) {
      if (wrapped) return 0;
      start = kDataStart;
      wrapped = true;
      continue;
    }
    uint32_t skipTo = 0;
    if (overlapsUsed(start, start + bytes, inUse, context, skipTo)) {
      if (wrapped && skipTo > origin) return 0;
      start = skipTo;
      continue;
    }
    // Push out whatever else is in the way.
    for (int i = count_ - 1; i >= 0; --i) {
      const PoolEntry& e = entries_[i];
      if (e.offset < start + bytes && e.offset + entryBytes(e) > start) removeAt(i);
    }
    return start;
  }
}

bool Pool::begin(const PoolEntry& info, InUse inUse, void* context) {
  if (!mounted_ || writing_ || info.frames == 0) return false;
  if (count_ == kMaxEntries) {
    // The directory is full: the oldest sample that isn't in use goes, oldest being the
    // next one the cursor would reach.
    const uint32_t capacity = capacityBytes();
    int oldest = -1;
    uint32_t best = 0xFFFFFFFFu;
    for (int i = 0; i < count_; ++i) {
      if (inUse && inUse(entries_[i], context)) continue;
      const uint32_t distance =
          (entries_[i].offset + capacity - cursor_) % (capacity ? capacity : 1);
      if (distance < best) {
        best = distance;
        oldest = i;
      }
    }
    if (oldest < 0) return false;
    removeAt(oldest);
  }
  const uint32_t offset = allocate(sampleBytes(info.frames, info.rate), inUse, context);
  if (offset == 0) return false;
  pending_ = info;
  pending_.offset = offset;
  pending_.name[sizeof(pending_.name) - 1] = '\0';
  written_ = 0;
  framesIn_ = 0;
  erasedTo_ = offset;
  pendingPeak_ = 0;
  stagedCount_ = 0;
  adpcmIndex_ = 0;
  writing_ = true;
  return true;
}

bool Pool::writeBytes(const void* data, uint32_t length) {
  const uint32_t needEnd = pending_.offset + written_ + length;
  while (erasedTo_ < needEnd) {
    if (!storage_.erase(erasedTo_, PoolStorage::kSector)) return false;
    erasedTo_ += PoolStorage::kSector;
  }
  if (!storage_.write(pending_.offset + written_, data, length)) return false;
  written_ += length;
  return true;
}

bool Pool::flushBlock() {
  uint8_t block[adpcm::kBlockBytes];
  adpcm::encodeBlock(staged_, stagedCount_, adpcmIndex_, block);
  stagedCount_ = 0;
  return writeBytes(block, sizeof(block));
}

bool Pool::add(const int16_t* frames, uint32_t count) {
  if (!writing_) return false;
  if (framesIn_ + count > pending_.frames) return false;
  for (uint32_t i = 0; i < count; ++i) {
    const int v = frames[i] < 0 ? -static_cast<int>(frames[i]) : frames[i];
    if (v > pendingPeak_) pendingPeak_ = static_cast<uint16_t>(v > 32767 ? 32767 : v);
  }
  framesIn_ += count;
  if (!poolAdpcm(pending_.rate)) return writeBytes(frames, count * 2u);
  static_assert(sizeof(staged_) / sizeof(staged_[0]) == adpcm::kBlockFrames, "a block");
  while (count > 0) {
    uint32_t n = static_cast<uint32_t>(adpcm::kBlockFrames - stagedCount_);
    if (n > count) n = count;
    for (uint32_t i = 0; i < n; ++i) staged_[stagedCount_ + static_cast<int>(i)] = frames[i];
    stagedCount_ += static_cast<int>(n);
    frames += n;
    count -= n;
    if (stagedCount_ == adpcm::kBlockFrames && !flushBlock()) return false;
  }
  return true;
}

int Pool::end() {
  if (!writing_) return -1;
  writing_ = false;
  if (stagedCount_ > 0 && !flushBlock()) return -1;
  if (framesIn_ == 0) return -1;
  pending_.frames = framesIn_;
  pending_.peak = pendingPeak_;
  // An older copy of the same file at the same rate is replaced.
  for (int i = count_ - 1; i >= 0; --i) {
    if (entries_[i].pathHash == pending_.pathHash && entries_[i].rate == pending_.rate) {
      removeAt(i);
    }
  }
  entries_[count_] = pending_;
  cursor_ = pending_.offset + entryBytes(pending_);
  const uint32_t end = storage_.size() / PoolStorage::kSector * PoolStorage::kSector;
  if (cursor_ >= end) cursor_ = kDataStart;
  dirty_ = true;
  return count_++;
}

void Pool::abort() { writing_ = false; }

bool Pool::commit() {
  if (!mounted_ || !dirty_) return mounted_;
  Header header{};
  header.magic = kMagic;
  header.version = kFormatVersion;
  header.count = static_cast<uint16_t>(count_);
  header.generation = generation_ + 1;
  header.cursor = cursor_;
  uint32_t crc = headerCrc(header);
  crc = crc32(entries_, count_ * sizeof(PoolEntry), crc);
  header.crc = crc;
  // The copy that isn't the newest, so the newest survives a cut.
  const uint32_t at = (header.generation % 2u == 0u) ? kDirectoryBytes : 0u;
  if (!storage_.erase(at, kDirectoryBytes)) return false;
  if (count_ > 0 && !storage_.write(at + sizeof(Header), entries_, count_ * sizeof(PoolEntry))) {
    return false;
  }
  // The header last: until it's there, this copy doesn't count.
  if (!storage_.write(at, &header, sizeof(header))) return false;
  generation_ = header.generation;
  dirty_ = false;
  return true;
}

}  // namespace sistra
