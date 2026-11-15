#include <sys/stat.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "cards/fingerprints.h"
#include "cards/json_stream.h"
#include "test.h"

using namespace cards;

namespace {

std::string hashOf(char c) { return std::string(64, c); }

std::string tempPath() {
  mkdir("build", 0755);
  return "build/fp_test.json";
}

// Writes `json` to a temp file, looks `sha` up, and removes the file.
FingerprintResult lookup(const std::string& json, const std::string& sha, FingerprintMatch& m) {
  const std::string file = tempPath();
  std::FILE* f = std::fopen(file.c_str(), "wb");
  if (f) {
    std::fwrite(json.data(), 1, json.size(), f);
    std::fclose(f);
  }
  const FingerprintResult r = findFingerprint(file.c_str(), sha.c_str(), m);
  std::remove(file.c_str());
  return r;
}

const char* kHead = "{\"version\":1,\"algorithm\":\"sha256\",\"address\":268435456,\"length\":16384,";

std::string entry(const std::string& hash, const char* title, const char* fw) {
  return "{\"hash\":\"" + hash + "\",\"cards\":[{\"id\":\"1\",\"title\":\"" + title +
         "\"}],\"firmware\":[{\"card\":\"1\",\"name\":\"" + fw + "\"}]}";
}

std::string file3() {
  return std::string(kHead) + "\"entries\":[" + entry(hashOf('a'), "First", "first.uf2") + "," +
         entry(hashOf('b'), "Middle", "middle.uf2") + "," +
         entry(hashOf('c'), "Last", "last.uf2") + "]}";
}

}  // namespace

TEST(cards_fingerprints_found_first_middle_last) {
  FingerprintMatch m;
  CHECK(lookup(file3(), hashOf('a'), m) == FingerprintResult::Found);
  CHECK(std::strcmp(m.title, "First") == 0);
  CHECK(std::strcmp(m.firmware, "first.uf2") == 0);
  CHECK_EQ(m.cards, 1);
  m = FingerprintMatch{};
  CHECK(lookup(file3(), hashOf('b'), m) == FingerprintResult::Found);
  CHECK(std::strcmp(m.title, "Middle") == 0);
  m = FingerprintMatch{};
  CHECK(lookup(file3(), hashOf('c'), m) == FingerprintResult::Found);
  CHECK(std::strcmp(m.title, "Last") == 0);
  CHECK(std::strcmp(m.firmware, "last.uf2") == 0);
}

TEST(cards_fingerprints_not_listed) {
  FingerprintMatch m;
  CHECK(lookup(file3(), hashOf('d'), m) == FingerprintResult::NotListed);
  CHECK(m.title[0] == '\0');
}

TEST(cards_fingerprints_shared_hash_counts_cards) {
  const std::string json =
      std::string(kHead) + "\"entries\":[{\"hash\":\"" + hashOf('a') +
      "\",\"cards\":[{\"title\":\"Twin One\"},{\"title\":\"Twin Two\"}],"
      "\"firmware\":[{\"name\":\"shared.uf2\"},{\"name\":\"other.uf2\"}]}]}";
  FingerprintMatch m;
  CHECK(lookup(json, hashOf('a'), m) == FingerprintResult::Found);
  CHECK_EQ(m.cards, 2);
  CHECK(std::strcmp(m.title, "Twin One") == 0);
  CHECK(std::strcmp(m.firmware, "shared.uf2") == 0);
}

TEST(cards_fingerprints_keys_in_any_order) {
  const std::string json =
      std::string(kHead) + "\"entries\":[{\"firmware\":[{\"name\":\"fw.uf2\",\"card\":\"9\"}],"
      "\"cards\":[{\"title\":\"Shuffled\",\"id\":\"9\"},{\"id\":\"8\",\"title\":\"Second\"}],"
      "\"hash\":\"" + hashOf('e') + "\"},{\"hash\":\"" + hashOf('f') + "\",\"cards\":[]}]}";
  FingerprintMatch m;
  CHECK(lookup(json, hashOf('e'), m) == FingerprintResult::Found);
  CHECK(std::strcmp(m.title, "Shuffled") == 0);
  CHECK(std::strcmp(m.firmware, "fw.uf2") == 0);
  CHECK_EQ(m.cards, 2);
}

TEST(cards_fingerprints_decoys_are_ignored) {
  const std::string h = hashOf('a');
  // A top-level hash, title and name; a nested object in a card with its own title; a hash
  // inside a card; and a card list that isn't a list. None of them is the entry's.
  const std::string json =
      "{\"hash\":\"" + hashOf('1') + "\",\"title\":\"Top\",\"name\":\"Top\",\"address\":268435456,"
      "\"length\":16384,\"other\":{\"entries\":[{\"hash\":\"" + hashOf('2') + "\"}]},"
      "\"entries\":[{\"title\":\"Entry level\",\"name\":\"Entry level\","
      "\"cards\":[{\"extra\":{\"title\":\"Nested\",\"hash\":\"" + hashOf('3') +
      "\"},\"hash\":\"" + hashOf('4') + "\",\"title\":\"Real\"}],"
      "\"firmware\":[{\"deep\":{\"name\":\"Nested\"},\"name\":\"real.uf2\"}],"
      "\"hash\":\"" + h + "\",\"meta\":{\"hash\":\"" + hashOf('5') + "\"}},"
      "{\"hash\":\"" + hashOf('6') + "\",\"cards\":{\"title\":\"Object not array\"}}]}";
  FingerprintMatch m;
  CHECK(lookup(json, h, m) == FingerprintResult::Found);
  CHECK(std::strcmp(m.title, "Real") == 0);
  CHECK(std::strcmp(m.firmware, "real.uf2") == 0);
  CHECK_EQ(m.cards, 1);
  for (char c : {'1', '2', '3', '4', '5'}) {
    CHECK(lookup(json, hashOf(c), m) == FingerprintResult::NotListed);
  }
  m = FingerprintMatch{};
  CHECK(lookup(json, hashOf('6'), m) == FingerprintResult::Found);
  CHECK_EQ(m.cards, 0);
  CHECK(m.title[0] == '\0');
}

TEST(cards_fingerprints_upper_case_query) {
  FingerprintMatch m;
  std::string sha = "AB" + std::string(62, 'C');
  const std::string json = std::string(kHead) + "\"entries\":[" +
                           entry("ab" + std::string(62, 'c'), "Case", "c.uf2") + "]}";
  CHECK(lookup(json, sha, m) == FingerprintResult::Found);
  const std::string upperFile = std::string(kHead) + "\"entries\":[" +
                                entry(sha, "Case", "c.uf2") + "]}";
  CHECK(lookup(upperFile, "ab" + std::string(62, 'c'), m) == FingerprintResult::Found);
}

TEST(cards_fingerprints_bad_query) {
  FingerprintMatch m;
  CHECK(lookup(file3(), "", m) == FingerprintResult::NotListed);
  CHECK(lookup(file3(), std::string(63, 'a'), m) == FingerprintResult::NotListed);
  CHECK(lookup(file3(), std::string(65, 'a'), m) == FingerprintResult::NotListed);
  CHECK(lookup(file3(), std::string(63, 'a') + "g", m) == FingerprintResult::NotListed);
  // Not read at all: a missing file doesn't matter.
  CHECK(findFingerprint("build/no_such_fp.json", "xyz", m) == FingerprintResult::NotListed);
}

TEST(cards_fingerprints_missing_file) {
  FingerprintMatch m;
  CHECK(findFingerprint("build/no_such_fp.json", hashOf('a').c_str(), m) ==
        FingerprintResult::NoFile);
}

TEST(cards_fingerprints_bad_files) {
  FingerprintMatch m;
  const std::string a = hashOf('a');
  CHECK(lookup("{\"entries\":[{\"hash\":", a, m) == FingerprintResult::BadFile);
  CHECK(lookup(std::string(kHead) + "\"entries\":[" + entry(hashOf('b'), "x", "y") + "]",
               a, m) == FingerprintResult::BadFile);  // never closed
  CHECK(lookup("", a, m) == FingerprintResult::BadFile);
  CHECK(lookup("[1,2,3]", a, m) == FingerprintResult::BadFile);
  CHECK(lookup("{\"version\":1,\"address\":268435456,\"length\":16384}", a, m) ==
        FingerprintResult::BadFile);  // no entries
  CHECK(lookup("{\"entries\":{\"hash\":\"" + a + "\"}}", a, m) == FingerprintResult::BadFile);
  const std::string e = "\"entries\":[" + entry(a, "T", "F") + "]";
  CHECK(lookup("{\"address\":268435457,\"length\":16384," + e + "}", a, m) ==
        FingerprintResult::BadFile);
  CHECK(lookup("{\"address\":268435456,\"length\":8192," + e + "}", a, m) ==
        FingerprintResult::BadFile);
  CHECK(lookup("{\"address\":\"268435456\"," + e + "}", a, m) == FingerprintResult::BadFile);
  // Both absent is accepted.
  CHECK(lookup("{" + e + "}", a, m) == FingerprintResult::Found);
  // Wrong values even when the entry isn't the one asked for.
  CHECK(lookup("{\"address\":1," + e + "}", hashOf('b'), m) == FingerprintResult::BadFile);
}

TEST(cards_fingerprints_address_after_entries) {
  const std::string a = hashOf('a');
  const std::string e = "\"entries\":[" + entry(a, "T", "F") + "]";
  FingerprintMatch m;
  CHECK(lookup("{" + e + ",\"address\":268435456,\"length\":16384}", a, m) ==
        FingerprintResult::Found);
  CHECK(lookup("{" + e + ",\"address\":268435456,\"length\":99}", a, m) ==
        FingerprintResult::BadFile);
  CHECK(lookup("{" + e + ",\"address\":5,\"length\":16384}", a, m) ==
        FingerprintResult::BadFile);
  CHECK(lookup("{" + e + ",\"address\":268435456}", a, m) == FingerprintResult::Found);
}

TEST(cards_fingerprints_folds_and_cuts_text) {
  const std::string a = hashOf('a');
  const std::string json =
      std::string(kHead) + "\"entries\":[{\"hash\":\"" + a +
      "\",\"cards\":[{\"title\":\"Caf\\u00e9 \\u201cMo\\u00f6g\\u201d \\u2014 " +
      std::string(80, 'x') + "\"}],\"firmware\":[{\"name\":\"" + std::string(300, 'n') +
      "\"}]}]}";
  FingerprintMatch m;
  CHECK(lookup(json, a, m) == FingerprintResult::Found);
  CHECK(std::strncmp(m.title, "Cafe \"Moog\" - xxx", 17) == 0);
  CHECK_EQ(static_cast<int>(std::strlen(m.title)), kCardTitleLength);
  CHECK_EQ(static_cast<int>(std::strlen(m.firmware)), kFirmwareNameLength);
  // Raw UTF-8 in the file too.
  const std::string raw = std::string(kHead) + "\"entries\":[" + entry(a, "Caf\xC3\xA9", "f") + "]}";
  CHECK(lookup(raw, a, m) == FingerprintResult::Found);
  CHECK(std::strcmp(m.title, "Cafe") == 0);
}

TEST(cards_fingerprints_entry_with_empty_or_missing_cards) {
  const std::string a = hashOf('a');
  FingerprintMatch m;
  CHECK(lookup(std::string(kHead) + "\"entries\":[{\"hash\":\"" + a + "\",\"cards\":[]}]}", a, m) ==
        FingerprintResult::Found);
  CHECK_EQ(m.cards, 0);
  CHECK(m.title[0] == '\0');
  CHECK(m.firmware[0] == '\0');
  m = FingerprintMatch{};
  CHECK(lookup(std::string(kHead) + "\"entries\":[{\"hash\":\"" + a + "\"}]}", a, m) ==
        FingerprintResult::Found);
  CHECK_EQ(m.cards, 0);
}

TEST(cards_fingerprints_a_long_file_is_read_in_pieces) {
  std::string json = std::string(kHead) + "\"entries\":[";
  for (int i = 0; i < 300; ++i) {
    char h[65];
    std::snprintf(h, sizeof(h), "%064x", i + 1);
    json += entry(h, "Filler card with a longish title", "filler_firmware.uf2") + ",";
  }
  json += entry(hashOf('9'), "Needle", "needle.uf2") + "]}";
  FingerprintMatch m;
  CHECK(lookup(json, hashOf('9'), m) == FingerprintResult::Found);
  CHECK(std::strcmp(m.title, "Needle") == 0);
}

TEST(cards_fingerprints_real_file) {
  const char* real = std::getenv("WSCARDS_REAL_FINGERPRINTS");
  if (!real || !*real) {
    std::printf("  (skipped: WSCARDS_REAL_FINGERPRINTS not set)\n");
    return;
  }
  // Collect every entry's hash with the JSON parser itself.
  struct Collect : JsonSink {
    std::vector<std::string> hashes;
    int tagDepth2 = 0;
    bool wantHash = false;
    std::string text;
    int entryDepth = 2;
    void onBegin(JsonType t, int depth, const char* key) override {
      wantHash = depth == 3 && t == JsonType::String && std::strcmp(key, "hash") == 0;
      text.clear();
    }
    void onText(const char* s, int n) override {
      if (wantHash) text.append(s, static_cast<size_t>(n));
    }
    void onEnd(JsonType t, int depth) override {
      if (wantHash && depth == 3 && t == JsonType::String) hashes.push_back(text);
      wantHash = false;
    }
  } collect;
  {
    JsonStream json(collect);
    std::FILE* f = std::fopen(real, "rb");
    CHECK(f != nullptr);
    if (!f) return;
    char buf[512];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) json.feed(buf, static_cast<int>(n));
    std::fclose(f);
    CHECK(json.finish());
  }
  CHECK(collect.hashes.size() > 10);
  int found = 0;
  const auto t0 = std::chrono::steady_clock::now();
  for (const std::string& h : collect.hashes) {
    FingerprintMatch m;
    const FingerprintResult r = findFingerprint(real, h.c_str(), m);
    CHECK(r == FingerprintResult::Found);
    CHECK(m.title[0] != '\0');
    if (r == FingerprintResult::Found) ++found;
  }
  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("  real fingerprints: %zu hashes, %d found, %.1f ms total, %.2f ms per lookup\n",
              collect.hashes.size(), found, ms, ms / static_cast<double>(collect.hashes.size()));
  FingerprintMatch m;
  CHECK(findFingerprint(real, hashOf('0').c_str(), m) == FingerprintResult::NotListed);
}
