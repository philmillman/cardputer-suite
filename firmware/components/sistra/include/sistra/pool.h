#pragma once
#include <cstdint>

#include "sistra/system_page.h"

namespace sistra {

// The flash the pool lives in. On the board it's the `samples` partition, memory-mapped so
// voices read it like RAM; on the desktop it's an array. Erasing and writing stall the
// flash cache on the board, so the firmware only calls them with the audio muted.
class PoolStorage {
 public:
  virtual ~PoolStorage() = default;
  virtual uint32_t size() const = 0;
  // Read-only view of the whole area.
  virtual const uint8_t* data() const = 0;
  // `offset` and `length` are multiples of kSector.
  virtual bool erase(uint32_t offset, uint32_t length) = 0;
  virtual bool write(uint32_t offset, const void* data, uint32_t length) = 0;

  static constexpr uint32_t kSector = 4096;
};

// One sample in the pool: mono, kept as `rate` says (16-bit or ADPCM, see kPoolRates), and
// where it came from. 64 bytes, stored as is in the directory.
struct PoolEntry {
  uint32_t pathHash = 0;  // hashText() of the path under /samples
  uint32_t fileSize = 0;  // of the WAV on the SD card, to notice it changing
  uint32_t fileTime = 0;
  uint32_t offset = 0;    // bytes from the start of the pool
  uint32_t frames = 0;
  uint16_t rate = 0;      // one of kPoolRates, with kAdpcmBit for ADPCM
  uint16_t peak = 0;      // largest absolute sample value
  char name[40] = "";     // the file name, for the screens
};
static_assert(sizeof(PoolEntry) == 64, "PoolEntry is stored as is");

// Samples kept in flash, filled from the SD card. A directory at the start says what's
// where; two copies of it alternate, so a write cut short by power loss leaves the other.
//
// Space is handed out in a ring: each new sample goes after the last one written,
// wrapping round to the start and pushing out the oldest samples in its way, except the
// ones the caller says are in use. So every sector gets written about as often as every
// other, and flash wear stays even.
class Pool {
 public:
  static constexpr int kMaxEntries = 128;
  static constexpr uint32_t kDirectoryBytes = 16 * 1024;
  static constexpr uint32_t kDataStart = 2 * kDirectoryBytes;

  // Which entries the current project uses, so allocation leaves them alone.
  using InUse = bool (*)(const PoolEntry& entry, void* context);

  explicit Pool(PoolStorage& storage) : storage_(storage) {}

  // Reads the newer good directory, or starts an empty one if there's none.
  bool mount();
  bool mounted() const { return mounted_; }
  // Forgets every sample.
  bool clear();

  int count() const { return count_; }
  const PoolEntry& entry(int index) const { return entries_[index]; }
  // -1 when there's no copy of that file at that rate.
  int find(uint32_t pathHash, uint32_t fileSize, uint32_t fileTime, uint16_t rate) const;
  int findByHash(uint32_t pathHash) const;
  // The newest copy of a file at a rate, whatever its size and time. -1 when none.
  int findPath(uint32_t pathHash, uint16_t rate) const;
  // A 16-bit sample's frames, or an ADPCM one's blocks.
  const int16_t* frames(const PoolEntry& entry) const;
  const int16_t* frames(int index) const { return frames(entries_[index]); }
  const uint8_t* bytes(const PoolEntry& entry) const;

  uint32_t capacityBytes() const;
  uint32_t usedBytes() const;
  // What a second of sound takes, kept as `rate` says (one of kPoolRates).
  static uint32_t bytesPerSecond(uint16_t rate);
  PoolSummary summary() const;

  // Writing one sample: begin with its size, add its frames in order, then end. Fails
  // when there's no room for it outside the samples in use. Nothing is visible until
  // end(), and nothing is kept across a restart until commit(). An ADPCM sample is coded
  // a block at a time as its frames come.
  bool begin(const PoolEntry& info, InUse inUse, void* context);
  bool add(const int16_t* frames, uint32_t count);
  // Returns the new entry's index, or -1.
  int end();
  void abort();
  bool writing() const { return writing_; }

  // Saves the directory, if it changed.
  bool commit();

 private:
  struct Header {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint32_t generation;
    uint32_t cursor;
    uint32_t crc;  // of the header before this field, then the entries
    uint32_t reserved[3];
  };
  static_assert(sizeof(Header) == 32, "Header is stored as is");
  static_assert(sizeof(Header) + kMaxEntries * sizeof(PoolEntry) <= kDirectoryBytes,
                "the directory fits its copy");

  bool readDirectory(uint32_t at, Header& header) const;
  uint32_t headerCrc(const Header& header) const;
  // Finds `bytes` of space from the cursor on, evicting what's in the way. Returns the
  // offset, or 0 when there's none.
  uint32_t allocate(uint32_t bytes, InUse inUse, void* context);
  void removeAt(int index);
  bool overlapsUsed(uint32_t from, uint32_t to, InUse inUse, void* context,
                    uint32_t& skipTo) const;
  bool writeBytes(const void* data, uint32_t length);
  bool flushBlock();

  PoolStorage& storage_;
  bool mounted_ = false;
  PoolEntry entries_[kMaxEntries];
  int count_ = 0;
  uint32_t generation_ = 0;
  uint32_t cursor_ = kDataStart;
  bool dirty_ = false;

  bool writing_ = false;
  PoolEntry pending_;
  uint32_t written_ = 0;      // bytes of the pending sample so far
  uint32_t framesIn_ = 0;     // frames of it added so far
  uint32_t erasedTo_ = 0;     // end of the sectors erased for it
  uint16_t pendingPeak_ = 0;
  // An ADPCM sample's frames waiting for their block to fill.
  int16_t staged_[256];
  int stagedCount_ = 0;
  int adpcmIndex_ = 0;
};

}  // namespace sistra
