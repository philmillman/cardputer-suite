#include "cards/card_writer.h"

#include <cstring>

namespace cards {

namespace {

// The boot ROM erases a whole 64KB block in one go when it's asked for one, which is
// several times quicker than sixteen sectors.
constexpr uint32_t kEraseRunBytes = 65536;
// The sizes a card smaller than 16MB could be.
constexpr uint32_t kSmallerCards[] = {2u << 20, 4u << 20, 8u << 20};

uint32_t roundDown(uint32_t value, uint32_t step) { return value - value % step; }

// True when every byte is the same, which is what an empty slot reads as.
bool allOneByte(const uint8_t* bytes, uint32_t count) {
  for (uint32_t i = 1; i < count; ++i) {
    if (bytes[i] != bytes[0]) return false;
  }
  return true;
}

uint32_t firstDifference(const uint8_t* a, const uint8_t* b, uint32_t count) {
  for (uint32_t i = 0; i < count; ++i) {
    if (a[i] != b[i]) return i;
  }
  return count;
}

}  // namespace

const char* writeErrorText(WriteError error) {
  switch (error) {
    case WriteError::None: return "Done";
    case WriteError::File: return "Firmware file is damaged";
    case WriteError::Link: return "Computer stopped answering";
    case WriteError::NoCard: return "No card in the slot";
    case WriteError::TooSmall: return "Card is too small";
    case WriteError::Mismatch: return "Card didn't verify";
  }
  return "";
}

void CardWriter::report(WritePhase phase, uint32_t done, uint32_t total) {
  if (observer_) observer_->onWriteProgress(phase, done, total);
}

WriteResult CardWriter::linkFailure(uint32_t address) {
  WriteResult result;
  result.error = WriteError::Link;
  result.address = address;
  result.deviceStatus = session_.lastStatus();
  return result;
}

WriteResult CardWriter::run(bool restart) {
  const WriteResult result = [&]() -> WriteResult {
    WriteResult failed;

    report(WritePhase::Checking, 0, 0);
    info_ = Uf2Info();
    const Uf2Error fileError = uf2Check(file_, info_);
    if (fileError != Uf2Error::None) {
      failed.error = WriteError::File;
      failed.fileError = fileError;
      return failed;
    }
    const auto fileFailure = [&](uint32_t address) {
      failed.error = WriteError::File;
      failed.fileError = Uf2Error::Read;
      failed.address = address;
      return failed;
    };

    const uint32_t firstSector = roundDown(info_.firstAddress, kSectorBytes);
    const uint32_t endSector = roundDown(info_.endAddress + kSectorBytes - 1, kSectorBytes);

    report(WritePhase::Writing, 0, info_.sectors);
    if (!session_.reset() || !session_.exitXip()) return linkFailure(firstSector);

    Uf2Sectors sectors(file_);
    if (!sectors.rewind()) return fileFailure(firstSector);
    // Everything below this is either erased already or not this firmware's to touch.
    uint32_t erasedTo = firstSector;
    uint32_t done = 0;
    for (;;) {
      uint32_t address = 0;
      const int got = sectors.next(address, sector_);
      if (got < 0) return fileFailure(address);
      if (got == 0) break;

      if (address >= erasedTo) {
        const uint32_t run = roundDown(address, kEraseRunBytes);
        const uint32_t from = run > erasedTo ? run : erasedTo;
        const uint32_t to = run + kEraseRunBytes < endSector ? run + kEraseRunBytes : endSector;
        if (!session_.erase(from, to - from)) return linkFailure(from);
        erasedTo = to;
      }
      if (!session_.write(address, sector_, kSectorBytes)) return linkFailure(address);

      if (done == 0) {
        // The ROM can't tell whether a card took the write, so ask for it back before
        // spending minutes on the rest.
        if (!session_.read(address, readBack_, kSectorBytes)) return linkFailure(address);
        if (std::memcmp(sector_, readBack_, kSectorBytes) != 0) {
          const bool nothingThere = allOneByte(readBack_, kSectorBytes);
          failed.error = nothingThere ? WriteError::NoCard : WriteError::Mismatch;
          failed.address = address + firstDifference(sector_, readBack_, kSectorBytes);
          return failed;
        }
        // A card smaller than the firmware wraps round: what was just written also
        // shows up one card-length along.
        const uint32_t offset = address - kFlashBase;
        for (const uint32_t size : kSmallerCards) {
          if (info_.endAddress - kFlashBase <= size) continue;
          const uint32_t twin = offset < size ? address + size : kFlashBase + offset % size;
          if (!session_.read(twin, readBack_, kSectorBytes)) return linkFailure(twin);
          if (std::memcmp(sector_, readBack_, kSectorBytes) == 0) {
            failed.error = WriteError::TooSmall;
            failed.address = twin;
            failed.cardBytes = size;
            return failed;
          }
        }
        // Reading put the flash back in run-in-place mode.
        if (!session_.exitXip()) return linkFailure(address);
      }
      report(WritePhase::Writing, ++done, info_.sectors);
    }

    report(WritePhase::Verifying, 0, info_.sectors);
    if (!session_.reset() || !session_.exitXip()) return linkFailure(firstSector);
    if (!sectors.rewind()) return fileFailure(firstSector);
    done = 0;
    for (;;) {
      uint32_t address = 0;
      const int got = sectors.next(address, sector_);
      if (got < 0) return fileFailure(address);
      if (got == 0) break;
      if (!session_.read(address, readBack_, kSectorBytes)) return linkFailure(address);
      const uint32_t differs = firstDifference(sector_, readBack_, kSectorBytes);
      if (differs != kSectorBytes) {
        failed.error = WriteError::Mismatch;
        failed.address = address + differs;
        return failed;
      }
      report(WritePhase::Verifying, ++done, info_.sectors);
    }

    if (restart) {
      report(WritePhase::Restarting, 0, 0);
      session_.reboot();
    }
    return WriteResult();
  }();

  report(result.ok() ? WritePhase::Done : WritePhase::Failed, 0, 0);
  return result;
}

}  // namespace cards
