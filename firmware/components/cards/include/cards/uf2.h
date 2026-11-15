#pragma once
#include <cstdint>

#include "cards/io.h"

namespace cards {

// A Workshop Computer program card is the RP2040's boot flash, which the chip sees from
// kFlashBase. Cards are 2MB or 16MB.
constexpr uint32_t kFlashBase = 0x10000000;
constexpr uint32_t kFlashEnd = 0x11000000;
constexpr uint32_t kSectorBytes = 4096;

// UF2: a file of 512-byte blocks, each carrying up to 476 bytes for one flash address.
//   0   u32  0x0A324655
//   4   u32  0x9E5D5157
//   8   u32  flags
//   12  u32  target address
//   16  u32  payload bytes
//   20  u32  block number
//   24  u32  number of blocks
//   28  u32  family id, when flags has kUf2FlagFamily
//   32       payload, then padding
//   508 u32  0x0AB16F30
// All little-endian.
constexpr uint32_t kUf2BlockBytes = 512;
constexpr uint32_t kUf2Magic0 = 0x0A324655;
constexpr uint32_t kUf2Magic1 = 0x9E5D5157;
constexpr uint32_t kUf2MagicEnd = 0x0AB16F30;
constexpr uint32_t kUf2FlagNotMainFlash = 0x00000001;
constexpr uint32_t kUf2FlagFamily = 0x00002000;
constexpr uint32_t kUf2FamilyRp2040 = 0xE48BFF56;
// The RP2040 takes whole 256-byte flash pages.
constexpr uint32_t kUf2PayloadBytes = 256;

enum class Uf2Error : uint8_t {
  None,
  Read,         // the file couldn't be read
  Size,         // empty, or not a whole number of blocks
  Magic,        // a block without the three magic numbers
  Family,       // a block that doesn't say which chip it's for
  Payload,      // a payload that isn't one 256-byte page
  BlockNumber,  // block numbers out of step, or the file stops before its count
  Address,      // outside the card, or not on a page boundary
  Order,        // pieces that overlap, or too many of them
  NoData,       // no block is for the RP2040's flash
};

// Short enough for a toast: "Not an RP2040 file".
const char* uf2ErrorText(Uf2Error error);

// A file's pages mostly run upwards in one go, but some firmwares are written in pieces:
// a settings page at the top of the card first, say, then the program from the bottom.
// Each stretch of rising addresses is a run.
constexpr int kUf2MaxRuns = 8;

struct Uf2Run {
  uint32_t block = 0;    // where it starts in the file
  uint32_t blocks = 0;   // how many of the file's blocks it covers
  uint32_t address = 0;  // of its first page
  uint32_t end = 0;      // one past its last page
};

struct Uf2Info {
  uint32_t fileBlocks = 0;    // every block in the file
  uint32_t dataBlocks = 0;    // blocks for the RP2040's flash
  uint32_t firstAddress = 0;  // of the lowest page
  uint32_t endAddress = 0;    // one past the highest page
  uint32_t sectors = 0;       // 4KB sectors holding at least one page
  uint32_t errorBlock = 0;    // which block failed, when one did
  // The runs, lowest address first, which needn't be the order they're in the file.
  Uf2Run runs[kUf2MaxRuns];
  int runCount = 0;
};

// Reads the whole file once and checks every block. Stricter than a computer's UF2 copy
// needs, because a card written wrong is a Computer that doesn't start:
//   - the file is a whole number of 512-byte blocks, and not empty
//   - every block has the three magic numbers
//   - block numbers count up from 0 to the count each block gives. A file may be several
//     UF2s joined end to end, as the format allows, each counting from 0 again, but it
//     can't stop partway through one
//   - blocks flagged kUf2FlagNotMainFlash are skipped, and so is a whole part built for
//     another chip's family: a file can carry a build for the RP2350 alongside. A part
//     that mixes our family with another is damaged, and refused
//   - every other block says its family, kUf2FamilyRp2040. One that names no family is
//     refused, since there's no telling what it was built for
//   - its payload is exactly kUf2PayloadBytes
//   - its address is a multiple of 256 with the whole page inside kFlashBase..kFlashEnd
//   - addresses go up, apart from at most kUf2MaxRuns - 1 steps back to start another
//     run, and no two runs touch the same 4KB sector
// Fills `info` as far as it got; errorBlock is the failing block's position in the file.
Uf2Error uf2Check(Reader& file, Uf2Info& info);

// Walks a file that uf2Check has passed, a 4KB sector at a time from the lowest address
// up, without ever holding more than one sector. Sectors with no page in the file are
// skipped.
class Uf2Sectors {
 public:
  // `info` is what uf2Check gave for this file, and has to outlive this.
  Uf2Sectors(Reader& file, const Uf2Info& info) : file_(file), info_(info) {}

  // Back to the first sector. False when the file can't be moved.
  bool rewind();
  // Fills `out` (kSectorBytes) with the next sector, 0xFF wherever the file has no page,
  // and sets `address` to where it starts (a multiple of 4096). Returns 1 when it gave a
  // sector, 0 after the last one, -1 when the file couldn't be read or isn't what
  // uf2Check passed.
  int next(uint32_t& address, uint8_t* out);

 private:
  // Reads blocks until one is for the flash, moving on to the next run when one ends.
  // 1, 0 at the end, or -1.
  int readPage();

  Reader& file_;
  const Uf2Info& info_;
  int run_ = 0;             // the run being read
  uint32_t blocksLeft_ = 0;  // of it
  bool started_ = false;
  bool pageWaiting_ = false;
  uint32_t pageAddress_ = 0;
  uint8_t page_[kUf2PayloadBytes] = {};
};

}  // namespace cards
