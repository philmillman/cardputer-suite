#include <cstring>

#include "cards/sha256.h"
#include "test.h"

using cards::Sha256;

namespace {

const char kEmpty[] = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
const char kAbc[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const char kNist56[] = "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1";
const char kMillionA[] = "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";

void hashOf(const char* text, char hex[Sha256::kHexLength + 1]) {
  Sha256 h;
  h.update(reinterpret_cast<const uint8_t*>(text), std::strlen(text));
  uint8_t digest[Sha256::kDigestBytes];
  h.finish(digest);
  Sha256::toHex(digest, hex);
}

}  // namespace

TEST(cards_sha256_empty) {
  char hex[Sha256::kHexLength + 1];
  Sha256 h;
  uint8_t digest[Sha256::kDigestBytes];
  h.finish(digest);
  Sha256::toHex(digest, hex);
  CHECK(std::strcmp(hex, kEmpty) == 0);
}

TEST(cards_sha256_abc) {
  char hex[Sha256::kHexLength + 1];
  hashOf("abc", hex);
  CHECK(std::strcmp(hex, kAbc) == 0);
}

TEST(cards_sha256_nist_56_bytes) {
  // 56 bytes is the length where the padding spills into a second block.
  char hex[Sha256::kHexLength + 1];
  hashOf("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", hex);
  CHECK(std::strcmp(hex, kNist56) == 0);
}

TEST(cards_sha256_million_a_in_uneven_chunks) {
  static const size_t kSizes[] = {1, 63, 64, 65, 1000};
  uint8_t chunk[1000];
  std::memset(chunk, 'a', sizeof(chunk));
  Sha256 h;
  size_t left = 1000000;
  int i = 0;
  while (left > 0) {
    size_t n = kSizes[i++ % 5];
    if (n > left) n = left;
    h.update(chunk, n);
    left -= n;
  }
  uint8_t digest[Sha256::kDigestBytes];
  h.finish(digest);
  char hex[Sha256::kHexLength + 1];
  Sha256::toHex(digest, hex);
  CHECK(std::strcmp(hex, kMillionA) == 0);
}

TEST(cards_sha256_split_at_every_offset) {
  uint8_t msg[200];
  for (size_t i = 0; i < sizeof(msg); ++i) msg[i] = static_cast<uint8_t>(i * 7 + 3);
  Sha256 whole;
  whole.update(msg, sizeof(msg));
  uint8_t want[Sha256::kDigestBytes];
  whole.finish(want);
  for (size_t cut = 0; cut <= sizeof(msg); ++cut) {
    Sha256 h;
    h.update(msg, cut);
    h.update(msg + cut, sizeof(msg) - cut);
    uint8_t got[Sha256::kDigestBytes];
    h.finish(got);
    CHECK(std::memcmp(got, want, sizeof(got)) == 0);
  }
}

TEST(cards_sha256_reset_allows_reuse) {
  Sha256 h;
  h.update(reinterpret_cast<const uint8_t*>("junk"), 4);
  uint8_t digest[Sha256::kDigestBytes];
  h.finish(digest);
  h.reset();
  h.update(reinterpret_cast<const uint8_t*>("abc"), 3);
  h.finish(digest);
  char hex[Sha256::kHexLength + 1];
  Sha256::toHex(digest, hex);
  CHECK(std::strcmp(hex, kAbc) == 0);
}

TEST(cards_sha256_to_hex) {
  uint8_t digest[Sha256::kDigestBytes];
  for (int i = 0; i < Sha256::kDigestBytes; ++i) digest[i] = static_cast<uint8_t>(0xf0 + i % 16);
  digest[0] = 0x00;
  digest[1] = 0x0a;
  digest[31] = 0xff;
  char hex[Sha256::kHexLength + 4];
  std::memset(hex, 'X', sizeof(hex));
  Sha256::toHex(digest, hex);
  CHECK_EQ(std::strlen(hex), 64);
  CHECK(std::strncmp(hex, "000a", 4) == 0);
  CHECK(hex[62] == 'f' && hex[63] == 'f');
  CHECK_EQ(hex[64], 0);
  CHECK_EQ(hex[65], 'X');
  for (int i = 0; i < 64; ++i) {
    CHECK((hex[i] >= '0' && hex[i] <= '9') || (hex[i] >= 'a' && hex[i] <= 'f'));
  }
}

TEST(cards_sha256_matches_hex) {
  Sha256 h;
  h.update(reinterpret_cast<const uint8_t*>("abc"), 3);
  uint8_t digest[Sha256::kDigestBytes];
  h.finish(digest);

  CHECK(Sha256::matchesHex(digest, kAbc));
  CHECK(!Sha256::matchesHex(digest, kEmpty));

  char upper[Sha256::kHexLength + 1];
  for (int i = 0; i <= Sha256::kHexLength; ++i) {
    const char c = kAbc[i];
    upper[i] = (c >= 'a' && c <= 'f') ? static_cast<char>(c - 'a' + 'A') : c;
  }
  CHECK(Sha256::matchesHex(digest, upper));

  // Off by one character, in the first and the last position.
  char bad[Sha256::kHexLength + 1];
  std::memcpy(bad, kAbc, sizeof(bad));
  bad[0] = bad[0] == '0' ? '1' : '0';
  CHECK(!Sha256::matchesHex(digest, bad));
  std::memcpy(bad, kAbc, sizeof(bad));
  bad[63] = bad[63] == '0' ? '1' : '0';
  CHECK(!Sha256::matchesHex(digest, bad));

  CHECK(!Sha256::matchesHex(digest, ""));
  CHECK(!Sha256::matchesHex(digest, "ba7816bf"));
  CHECK(!Sha256::matchesHex(
      digest, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015a"));

  char longer[Sha256::kHexLength + 3];
  std::memcpy(longer, kAbc, Sha256::kHexLength);
  longer[64] = '0';
  longer[65] = '\0';
  CHECK(!Sha256::matchesHex(digest, longer));

  // A non-hex character in the right place is a mismatch, not a crash.
  std::memcpy(bad, kAbc, sizeof(bad));
  bad[10] = 'g';
  CHECK(!Sha256::matchesHex(digest, bad));

  CHECK(!Sha256::matchesHex(digest, nullptr));
}
