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
  Family,       // not marked as for the RP2040
  Payload,      // a payload that isn't one 256-byte page
  BlockNumber,  // block numbers out of step, or a block count that changes or is wrong
  Address,      // outside the card, or not on a page boundary
  Order,        // an address at or below the one before it
  NoData,       // no block is for the flash
};

// Short enough for a toast: "Not an RP2040 file".
const char* uf2ErrorText(Uf2Error error);

struct Uf2Info {
  uint32_t fileBlocks = 0;    // every block in the file
  uint32_t dataBlocks = 0;    // blocks for the flash
  uint32_t firstAddress = 0;  // of the lowest page
  uint32_t endAddress = 0;    // one past the highest page
  uint32_t sectors = 0;       // 4KB sectors holding at least one page
  uint32_t errorBlock = 0;    // which block failed, when one did
};

// Reads the whole file once and checks every block. Stricter than a computer's UF2 copy
// needs, because a card written wrong is a Computer that doesn't start:
//   - the file is a whole number of 512-byte blocks, and not empty
//   - every block has the three magic numbers
//   - blocks flagged kUf2FlagNotMainFlash are skipped, and count for nothing below
//   - every other block has kUf2FlagFamily and the family kUf2FamilyRp2040
//   - its payload is exactly kUf2PayloadBytes
//   - its address is a multiple of 256 with the whole page inside kFlashBase..kFlashEnd
//   - addresses only go up
//   - block numbers count from 0 over every block in the file, and each block's number
//     of blocks is the file's
// Fills `info` as far as it got; errorBlock is the failing block's position in the file.
Uf2Error uf2Check(Reader& file, Uf2Info& info);

// Walks a file that uf2Check has passed, a 4KB sector at a time, without ever holding
// more than one sector. Sectors with no page in the file are skipped.
class Uf2Sectors {
 public:
  explicit Uf2Sectors(Reader& file) : file_(file) {}

  // Back to the first sector. False when the file can't be moved.
  bool rewind();
  // Fills `out` (kSectorBytes) with the next sector, 0xFF wherever the file has no page,
  // and sets `address` to where it starts (a multiple of 4096). Returns 1 when it gave a
  // sector, 0 after the last one, -1 when the file couldn't be read or isn't what
  // uf2Check passed.
  int next(uint32_t& address, uint8_t* out);

 private:
  // Reads blocks until one is for the flash. 1, 0 at the end, or -1.
  int readPage();

  Reader& file_;
  bool started_ = false;
  bool pageWaiting_ = false;
  uint32_t pageAddress_ = 0;
  uint8_t page_[kUf2PayloadBytes] = {};
};

}  // namespace cards
