#pragma once
#include <cstddef>
#include <cstdint>

namespace cards {

// SHA-256 (FIPS 180-4), in plain C++ so it runs on a desktop and needs nothing from the
// chip. For checking a downloaded file against the catalogue, and for naming the card in
// the slot from its first 16KB.
class Sha256 {
 public:
  static constexpr int kDigestBytes = 32;
  static constexpr int kHexLength = 64;

  Sha256() { reset(); }
  void reset();
  void update(const uint8_t* data, size_t length);
  // Finishes and writes the 32 bytes. Call reset() before using it again.
  void finish(uint8_t out[kDigestBytes]);

  // The digest as 64 lowercase hex characters and a terminator.
  static void toHex(const uint8_t digest[kDigestBytes], char out[kHexLength + 1]);
  // True when `hex` is 64 hex characters, either case, naming `digest`.
  static bool matchesHex(const uint8_t digest[kDigestBytes], const char* hex);

 private:
  void block(const uint8_t* data);

  uint32_t state_[8];
  uint64_t bytes_;
  uint8_t buffer_[64];
  int buffered_;
};

}  // namespace cards
