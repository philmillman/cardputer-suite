#pragma once
#include <cstdint>

#include "cards/catalog.h"

namespace cards {

// The Workshop Computer site publishes a fingerprint for every firmware it knows: the
// SHA-256 of the first 16KB of the card it makes. Reading those 16KB back from a card and
// looking the hash up says which card is in the slot. The file, firmware-fingerprints.json
// (kept as wscards/fingerprints.json), looks like this:
//
//   { "version": 1, "algorithm": "sha256", "address": 268435456, "length": 16384,
//     "entries": [ { "hash": "<64 hex>",
//                    "cards": [ { "id": "...", "slug": "...", "title": "..." } ],
//                    "firmware": [ { "card": "...", "name": "..." } ] }, ... ] }
//
// A hash can belong to more than one card, when they share a firmware.
constexpr uint32_t kFingerprintBytes = 16384;

enum class FingerprintResult : uint8_t {
  Found,
  NotListed,  // the file was read, and no entry has this hash
  NoFile,     // there's no fingerprints file, or it can't be read
  BadFile,    // it isn't the file described above, or is for a different address or length
};

struct FingerprintMatch {
  char title[kCardTitleLength + 1] = "";        // the first card with this hash
  char firmware[kFirmwareNameLength + 1] = "";  // and its firmware's name
  int cards = 0;                                // how many cards have it
};

// Looks `sha256` (64 hex characters, either case) up in the file at `path`, reading it
// through in small pieces. Text is folded to ASCII, as the catalogue's is.
FingerprintResult findFingerprint(const char* path, const char* sha256, FingerprintMatch& out);

}  // namespace cards
