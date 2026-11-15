#pragma once
#include <cstdint>

#include "cards/io.h"
#include "cards/picoboot.h"
#include "cards/uf2.h"

namespace cards {

enum class WritePhase : uint8_t {
  Idle,
  Checking,    // reading the file through
  Writing,     // erasing and writing the card
  Verifying,   // reading the card back
  Restarting,  // asking the Computer to start the card
  Done,
  Failed,
};

enum class WriteError : uint8_t {
  None,
  File,       // the UF2 didn't pass; see fileError
  Link,       // the Computer stopped answering; see deviceStatus
  NoCard,     // what was written didn't read back at all: no card in the slot
  TooSmall,   // the card is smaller than the firmware
  Mismatch,   // the card read back different after a full write; see address
};

struct WriteResult {
  WriteError error = WriteError::None;
  Uf2Error fileError = Uf2Error::None;
  uint32_t address = 0;       // where it went wrong, when that means something
  uint32_t deviceStatus = 0;  // picoboot::StatusCode, for Link
  uint32_t cardBytes = 0;     // for TooSmall: the size the card turned out to be
  // An erase was sent, so on a failure the card may be part written and won't run.
  bool cardTouched = false;
  // The Computer was told to start the card. False on success means it needs its reset
  // button pressed.
  bool restarted = false;
  bool ok() const { return error == WriteError::None; }
};

// Two lines' worth at most: "No card in the slot".
const char* writeErrorText(WriteError error);

// Told how far the write has got. For Writing and Verifying, `done` of `total` is 4KB
// sectors from the firmware's first to its last, counting any it skips.
class WriteObserver {
 public:
  virtual ~WriteObserver() = default;
  virtual void onWriteProgress(WritePhase phase, uint32_t done, uint32_t total) = 0;
};

// Writes a UF2 to the card in a Computer that is sitting in its boot ROM:
//
//   1. Check the whole file (uf2Check). Nothing is sent before it passes.
//   2. Reset the interface and take the flash out of run-in-place mode.
//   3. Erase one sector, with a short wait. With nothing in the slot the ROM can wait on
//      the missing card for ever, and that shows here before anything else is tried.
//   4. For each 4KB sector the file has, in order: erase ahead, 64KB at a time, then
//      write it. Everything from the firmware's first sector to its last is erased,
//      including what it skips, as the Workshop Computer site's flasher does, and
//      nothing past its last sector is.
//   5. Straight after the first sector that isn't blank, read it back. If nothing came
//      back, there's no card.
//   6. If the firmware reaches past 2MB, 4MB or 8MB, look at that sector's twin that far
//      along, before and after writing it. A small card wraps round, so the twin turning
//      into the sector means the card is that size, and too small.
//   7. Read every sector back and compare.
//   8. Restart the Computer.
//
// Holds two sectors and nothing else, so a 16MB firmware costs the same RAM as a small
// one.
class CardWriter {
 public:
  CardWriter(Transport& transport, Reader& file, WriteObserver* observer = nullptr)
      : session_(transport), file_(file), observer_(observer) {}

  // Blocks until it's done, for minutes with a 16MB firmware. With `restart` false it
  // stops after verifying.
  WriteResult run(bool restart = true);

  // What uf2Check found, once run() has got that far.
  const Uf2Info& info() const { return info_; }

 private:
  void report(WritePhase phase, uint32_t done, uint32_t total);
  WriteResult work(bool restart);

  picoboot::Session session_;
  Reader& file_;
  WriteObserver* observer_;
  Uf2Info info_;
  uint8_t sector_[kSectorBytes];
  uint8_t readBack_[kSectorBytes];
};

}  // namespace cards
