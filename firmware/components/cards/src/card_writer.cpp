#include "cards/card_writer.h"

#include <cstring>

namespace cards {

namespace {

// Erases go 64KB at a time. The ROM does them a sector at a time either way, so this
// only saves round trips, and keeps one command well inside its timeout.
constexpr uint32_t kEraseRunBytes = 65536;
// The sizes a card smaller than 16MB could be.
constexpr uint32_t kSmallerCards[] = {2u << 20, 4u << 20, 8u << 20};
constexpr int kSmallerCardCount = sizeof(kSmallerCards) / sizeof(kSmallerCards[0]);

uint32_t roundDown(uint32_t value, uint32_t step) { return value - value % step; }

// True when every byte is the same, which is what an empty slot reads as, and what a
// blank stretch of firmware looks like.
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

WriteResult CardWriter::run(bool restart) {
  const WriteResult result = work(restart);
  report(result.ok() ? WritePhase::Done : WritePhase::Failed, 0, 0);
  return result;
}

WriteResult CardWriter::work(bool restart) {
  // Filled in as it goes, and returned as it stands at the first thing that goes wrong.
  WriteResult result;
  const auto fail = [&](WriteError error, uint32_t address) {
    result.error = error;
    result.address = address;
    return result;
  };
  const auto linkFailure = [&](uint32_t address) {
    result.deviceStatus = session_.lastStatus();
    return fail(WriteError::Link, address);
  };
  const auto fileFailure = [&](uint32_t address) {
    result.fileError = Uf2Error::Read;
    return fail(WriteError::File, address);
  };

  report(WritePhase::Checking, 0, 0);
  info_ = Uf2Info();
  result.fileError = uf2Check(file_, info_);
  if (result.fileError != Uf2Error::None) return fail(WriteError::File, 0);

  const uint32_t firstSector = roundDown(info_.firstAddress, kSectorBytes);
  const uint32_t endSector = roundDown(info_.endAddress + kSectorBytes - 1, kSectorBytes);
  const uint32_t total = (endSector - firstSector) / kSectorBytes;
  const auto sectorsTo = [&](uint32_t address) { return (address - firstSector) / kSectorBytes; };

  report(WritePhase::Writing, 0, total);
  if (!session_.reset() || !session_.exitXip()) return linkFailure(firstSector);

  Uf2Sectors sectors(file_, info_);
  if (!sectors.rewind()) return fileFailure(firstSector);
  uint32_t erasedTo = firstSector;
  bool probed = false;
  for (;;) {
    uint32_t address = 0;
    const int got = sectors.next(address, sector_);
    if (got < 0) return fileFailure(address);
    if (got == 0) break;

    // Erase up to the end of this sector's 64KB run, and whatever the firmware skipped
    // on the way here, but nothing past its last sector.
    const uint32_t run = roundDown(address, kEraseRunBytes) + kEraseRunBytes;
    const uint32_t target = run < endSector ? run : endSector;
    while (erasedTo < target) {
      const bool first = !result.cardTouched;
      uint32_t size = kEraseRunBytes - erasedTo % kEraseRunBytes;
      if (size > target - erasedTo) size = target - erasedTo;
      // The first erase is one sector with a short wait. With nothing in the slot the
      // ROM can sit waiting for the card to finish erasing, for ever.
      if (first) size = kSectorBytes;
      result.cardTouched = true;
      const uint32_t wait = first ? picoboot::kFirstEraseTimeoutMs : picoboot::kEraseTimeoutMs;
      if (!session_.erase(erasedTo, size, wait)) {
        if (first && session_.lastBusy()) {
          session_.reset();  // lets the ROM give up on the erase
          return fail(WriteError::NoCard, erasedTo);
        }
        return linkFailure(erasedTo);
      }
      erasedTo += size;
      // Only worth saying while crossing a stretch the firmware skips.
      if (erasedTo <= address) report(WritePhase::Writing, sectorsTo(erasedTo), total);
    }

    // The ROM can't tell whether a card took a write, so the first sector with something
    // in it is read back at once, before minutes are spent on the rest. A blank sector
    // can't be told from an empty slot, so it isn't the one to ask about.
    const bool probe = !probed && !allOneByte(sector_, kSectorBytes);
    // A card smaller than the firmware wraps round: writing this sector also changes
    // what shows one card-length along. So look there before the write, and again after.
    bool twinAlready[kSmallerCardCount] = {};
    const auto twinOf = [&](uint32_t size) {
      const uint32_t offset = address - kFlashBase;
      return offset < size ? address + size : kFlashBase + offset % size;
    };
    const auto reaches = [&](uint32_t size) { return info_.endAddress - kFlashBase > size; };
    if (probe) {
      for (int i = 0; i < kSmallerCardCount; ++i) {
        if (!reaches(kSmallerCards[i])) continue;
        const uint32_t twin = twinOf(kSmallerCards[i]);
        if (!session_.read(twin, readBack_, kSectorBytes)) return linkFailure(twin);
        twinAlready[i] = std::memcmp(sector_, readBack_, kSectorBytes) == 0;
      }
    }

    if (!session_.write(address, sector_, kSectorBytes)) return linkFailure(address);

    if (probe) {
      probed = true;
      if (!session_.read(address, readBack_, kSectorBytes)) return linkFailure(address);
      const uint32_t differs = firstDifference(sector_, readBack_, kSectorBytes);
      if (differs != kSectorBytes) {
        const bool nothingThere = allOneByte(readBack_, kSectorBytes);
        return fail(nothingThere ? WriteError::NoCard : WriteError::Mismatch, address + differs);
      }
      for (int i = 0; i < kSmallerCardCount; ++i) {
        if (!reaches(kSmallerCards[i]) || twinAlready[i]) continue;
        const uint32_t twin = twinOf(kSmallerCards[i]);
        if (!session_.read(twin, readBack_, kSectorBytes)) return linkFailure(twin);
        if (std::memcmp(sector_, readBack_, kSectorBytes) == 0) {
          result.cardBytes = kSmallerCards[i];
          return fail(WriteError::TooSmall, twin);
        }
      }
    }
    report(WritePhase::Writing, sectorsTo(address) + 1, total);
  }

  report(WritePhase::Verifying, 0, total);
  // As the site's flasher does before it reads back.
  if (!session_.reset() || !session_.exitXip()) return linkFailure(firstSector);
  if (!sectors.rewind()) return fileFailure(firstSector);
  for (;;) {
    uint32_t address = 0;
    const int got = sectors.next(address, sector_);
    if (got < 0) return fileFailure(address);
    if (got == 0) break;
    if (!session_.read(address, readBack_, kSectorBytes)) return linkFailure(address);
    const uint32_t differs = firstDifference(sector_, readBack_, kSectorBytes);
    if (differs != kSectorBytes) return fail(WriteError::Mismatch, address + differs);
    report(WritePhase::Verifying, sectorsTo(address) + 1, total);
  }

  if (restart) {
    report(WritePhase::Restarting, 0, 0);
    result.restarted = session_.reboot();
  }
  return result;
}

}  // namespace cards
