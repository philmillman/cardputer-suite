#include "cards/uf2.h"

#include <cstring>

namespace cards {

namespace {

uint32_t le32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
         static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

// Fields of a block, at the offsets in the header comment.
constexpr int kOffFlags = 8;
constexpr int kOffAddress = 12;
constexpr int kOffPayload = 16;
constexpr int kOffBlockNo = 20;
constexpr int kOffBlockCount = 24;
constexpr int kOffFamily = 28;
constexpr int kOffData = 32;
constexpr int kOffMagicEnd = 508;

// Reads one whole block. 1 when it did, 0 at a clean end of file, -1 on an error or when the
// file ends partway through a block.
int readBlock(Reader& file, uint8_t* block) {
  int have = 0;
  while (have < static_cast<int>(kUf2BlockBytes)) {
    const int got = file.read(block + have, static_cast<int>(kUf2BlockBytes) - have);
    if (got < 0) return -1;
    if (got == 0) return have == 0 ? 0 : -1;
    have += got;
  }
  return 1;
}

bool hasMagics(const uint8_t* block) {
  return le32(block) == kUf2Magic0 && le32(block + 4) == kUf2Magic1 &&
         le32(block + kOffMagicEnd) == kUf2MagicEnd;
}

// Not for the RP2040's flash: flagged as something else, or for another chip's family.
bool isSkipped(const uint8_t* block) {
  const uint32_t flags = le32(block + kOffFlags);
  if (flags & kUf2FlagNotMainFlash) return true;
  return (flags & kUf2FlagFamily) && le32(block + kOffFamily) != kUf2FamilyRp2040;
}

}  // namespace

const char* uf2ErrorText(Uf2Error error) {
  switch (error) {
    case Uf2Error::None: return "Fine";
    case Uf2Error::Read: return "Can't read the file";
    case Uf2Error::Size: return "Not a UF2 file";
    case Uf2Error::Magic: return "Not a UF2 file";
    case Uf2Error::Family: return "Not an RP2040 file";
    case Uf2Error::Payload: return "Odd block size";
    case Uf2Error::BlockNumber: return "File cut short";
    case Uf2Error::Address: return "Outside the card";
    case Uf2Error::Order: return "Blocks out of order";
    case Uf2Error::NoData: return "Nothing to write";
  }
  return "Unknown error";
}

// When one block is wrong in several ways, the first of these that applies is reported:
// magics, family, payload size, address range and alignment, ascending order, then block
// number and count. Skipped blocks only get the magics and block number checks, since the
// rest of what they carry means nothing to us.
//
// Block numbers are checked a part at a time: a file can be several UF2s end to end, each
// numbered from 0 with its own count.
Uf2Error uf2Check(Reader& file, Uf2Info& info) {
  info = Uf2Info{};
  const uint32_t size = file.size();
  if (size == 0 || size % kUf2BlockBytes != 0) return Uf2Error::Size;
  const uint32_t blocks = size / kUf2BlockBytes;
  info.fileBlocks = blocks;
  if (!file.seek(0)) return Uf2Error::Read;

  uint8_t block[kUf2BlockBytes];
  uint32_t lastAddress = 0;
  uint32_t lastSector = 0;
  uint32_t partNext = 0;   // the block number due next in this part
  uint32_t partCount = 0;  // how many blocks this part says it has; 0 between parts
  // A part is for one chip. A block for another chip in the middle of ours is a damaged
  // file, not something to skip, or the card would be written with a hole in it.
  bool partOurs = false;
  bool partOther = false;
  for (uint32_t i = 0; i < blocks; ++i) {
    info.errorBlock = i;
    if (readBlock(file, block) != 1) return Uf2Error::Read;
    if (!hasMagics(block)) return Uf2Error::Magic;
    if (partCount == 0) partOurs = partOther = false;
    const bool skipped = isSkipped(block);
    const uint32_t flags = le32(block + kOffFlags);
    if (!(flags & kUf2FlagNotMainFlash)) {
      if (!(flags & kUf2FlagFamily)) return Uf2Error::Family;
      (skipped ? partOther : partOurs) = true;
      if (partOurs && partOther) return Uf2Error::Family;
    }

    if (!skipped) {
      if (le32(block + kOffPayload) != kUf2PayloadBytes) return Uf2Error::Payload;
      const uint32_t address = le32(block + kOffAddress);
      // Compared as an offset so a page near 4GB can't wrap.
      if (address % kUf2PayloadBytes != 0 || address < kFlashBase ||
          address - kFlashBase > kFlashEnd - kFlashBase - kUf2PayloadBytes) {
        return Uf2Error::Address;
      }
      if (info.dataBlocks > 0 && address <= lastAddress) return Uf2Error::Order;
    }

    if (partCount == 0) {
      partCount = le32(block + kOffBlockCount);
      partNext = 0;
      if (partCount == 0) return Uf2Error::BlockNumber;
    }
    if (le32(block + kOffBlockNo) != partNext || le32(block + kOffBlockCount) != partCount) {
      return Uf2Error::BlockNumber;
    }
    if (++partNext == partCount) partCount = 0;
    if (skipped) continue;

    const uint32_t address = le32(block + kOffAddress);
    const uint32_t sector = address / kSectorBytes;
    if (info.dataBlocks == 0) {
      info.firstAddress = address;
      info.sectors = 1;
    } else if (sector != lastSector) {
      ++info.sectors;
    }
    lastAddress = address;
    lastSector = sector;
    info.endAddress = address + kUf2PayloadBytes;
    ++info.dataBlocks;
  }

  // Stopping partway through a part is a download that was cut off.
  if (partCount != 0) {
    info.errorBlock = blocks;  // the one that should have come next
    return Uf2Error::BlockNumber;
  }
  info.errorBlock = 0;
  if (info.dataBlocks == 0) return Uf2Error::NoData;
  return Uf2Error::None;
}

bool Uf2Sectors::rewind() {
  pageWaiting_ = false;
  started_ = file_.seek(0);
  return started_;
}

int Uf2Sectors::readPage() {
  uint8_t block[kUf2BlockBytes];
  for (;;) {
    const int got = readBlock(file_, block);
    if (got <= 0) return got;
    if (!hasMagics(block)) return -1;
    if (isSkipped(block)) continue;
    const uint32_t address = le32(block + kOffAddress);
    if (le32(block + kOffPayload) != kUf2PayloadBytes || address % kUf2PayloadBytes != 0 ||
        address < kFlashBase || address - kFlashBase > kFlashEnd - kFlashBase - kUf2PayloadBytes) {
      return -1;
    }
    pageAddress_ = address;
    std::memcpy(page_, block + kOffData, kUf2PayloadBytes);
    pageWaiting_ = true;
    return 1;
  }
}

int Uf2Sectors::next(uint32_t& address, uint8_t* out) {
  if (!started_ && !rewind()) return -1;
  if (!pageWaiting_) {
    const int got = readPage();
    if (got <= 0) return got;
  }
  const uint32_t sector = pageAddress_ - pageAddress_ % kSectorBytes;
  std::memset(out, 0xFF, kSectorBytes);
  // Pages ascend, so the sector is done at the first page that lands beyond it.
  while (pageWaiting_ && pageAddress_ - pageAddress_ % kSectorBytes == sector) {
    std::memcpy(out + (pageAddress_ - sector), page_, kUf2PayloadBytes);
    pageWaiting_ = false;
    if (readPage() < 0) return -1;
  }
  address = sector;
  return 1;
}

}  // namespace cards
