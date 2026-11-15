#include "cards/fingerprints.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "cards/json_stream.h"

namespace cards {

namespace {

constexpr uint32_t kAddress = 0x10000000u;
constexpr uint32_t kLength = 16384u;

enum class Tag : uint8_t { Other, Entries, Address, Length, Hash, Cards, Firmware, Title, Name };

Tag tagFor(const char* key) {
  if (std::strcmp(key, "entries") == 0) return Tag::Entries;
  if (std::strcmp(key, "address") == 0) return Tag::Address;
  if (std::strcmp(key, "length") == 0) return Tag::Length;
  if (std::strcmp(key, "hash") == 0) return Tag::Hash;
  if (std::strcmp(key, "cards") == 0) return Tag::Cards;
  if (std::strcmp(key, "firmware") == 0) return Tag::Firmware;
  if (std::strcmp(key, "title") == 0) return Tag::Title;
  if (std::strcmp(key, "name") == 0) return Tag::Name;
  return Tag::Other;
}

// A piece of text collected into a fixed buffer; what doesn't fit is dropped.
template <int N>
struct Text {
  char data[N] = "";
  int length = 0;
  bool overflow = false;
  void clear() {
    length = 0;
    overflow = false;
    data[0] = '\0';
  }
  void add(const char* text, int count) {
    for (int i = 0; i < count; ++i) {
      if (length >= N - 1) {
        overflow = true;
        return;
      }
      data[length++] = text[i];
    }
    data[length] = '\0';
  }
};

class FingerprintSink : public JsonSink {
 public:
  explicit FingerprintSink(const char* wanted) : wanted_(wanted) {}

  void onBegin(JsonType type, int depth, const char* key) override {
    if (depth >= kDepth) return;
    tag_[depth] = depth == 0 ? Tag::Other : tagFor(key);
    type_[depth] = type;
    target_ = Target::None;
    if (depth == 0) {
      rootIsObject_ = type == JsonType::Object;
    } else if (!rootIsObject_) {
      return;
    } else if (depth == 1) {
      if (tag_[1] == Tag::Entries && type == JsonType::Array) {
        sawEntries_ = true;
      } else if (tag_[1] == Tag::Address || tag_[1] == Tag::Length) {
        if (type != JsonType::Number) {
          bad_ = true;
        } else {
          number_.clear();
          numberFor_ = tag_[1];
          target_ = Target::Number;
        }
      }
    } else if (depth == 2) {
      if (inEntries() && type == JsonType::Object) {
        hash_.clear();
        title_.clear();
        firmware_.clear();
        cards_ = 0;
        firmwares_ = 0;
      }
    } else if (inEntry()) {
      select(type, depth);
    }
  }

  void onText(const char* text, int length) override {
    if (target_ == Target::Number) number_.add(text, length);
    else if (target_ == Target::Hash) hash_.add(text, length);
    else if (target_ == Target::Title) title_.add(text, length);
    else if (target_ == Target::Firmware) firmware_.add(text, length);
  }

  void onEnd(JsonType type, int depth) override {
    target_ = Target::None;
    if (depth >= kDepth || !rootIsObject_) return;
    if (depth == 0) {
      rootEnded_ = true;
    } else if (depth == 1 && type == JsonType::Number) {
      endNumber();
    } else if (depth == 2 && type == JsonType::Object && inEntries() && !found_) {
      if (!hash_.overflow && matches()) {
        found_ = true;
        foldToAscii(title_.data, match_.title, sizeof(match_.title));
        foldToAscii(firmware_.data, match_.firmware, sizeof(match_.firmware));
        match_.cards = cards_;
      }
    }
  }

  bool found() const { return found_; }
  bool bad() const { return bad_; }
  bool sawEntries() const { return sawEntries_; }
  bool settled() const { return addressSeen_ && lengthSeen_; }
  bool rootEnded() const { return rootEnded_; }

  const FingerprintMatch& match() const { return match_; }

 private:
  static constexpr int kDepth = 6;
  enum class Target : uint8_t { None, Number, Hash, Title, Firmware };

  bool inEntries() const {
    return tag_[1] == Tag::Entries && type_[1] == JsonType::Array;
  }
  bool inEntry() const { return inEntries() && type_[2] == JsonType::Object; }

  void select(JsonType type, int depth) {
    if (depth == 3) {
      if (tag_[3] == Tag::Hash && type == JsonType::String) {
        hash_.clear();
        target_ = Target::Hash;
      }
    } else if (depth == 4) {
      if (type != JsonType::Object || type_[3] != JsonType::Array) return;
      if (tag_[3] == Tag::Cards) {
        ++cards_;
        if (cards_ == 1) title_.clear();
      } else if (tag_[3] == Tag::Firmware) {
        ++firmwares_;
        if (firmwares_ == 1) firmware_.clear();
      }
    } else if (depth == 5) {
      if (type != JsonType::String || type_[4] != JsonType::Object || type_[3] != JsonType::Array) {
        return;
      }
      if (tag_[3] == Tag::Cards && cards_ == 1 && tag_[5] == Tag::Title) {
        title_.clear();
        target_ = Target::Title;
      } else if (tag_[3] == Tag::Firmware && firmwares_ == 1 && tag_[5] == Tag::Name) {
        firmware_.clear();
        target_ = Target::Firmware;
      }
    }
  }

  void endNumber() {
    char* end = nullptr;
    const unsigned long value = std::strtoul(number_.data, &end, 10);
    const bool whole = number_.length > 0 && !number_.overflow && end && *end == '\0';
    if (numberFor_ == Tag::Address) {
      addressSeen_ = true;
      if (!whole || value != kAddress) bad_ = true;
    } else if (numberFor_ == Tag::Length) {
      lengthSeen_ = true;
      if (!whole || value != kLength) bad_ = true;
    }
  }

  bool matches() const {
    if (std::strlen(hash_.data) != 64) return false;
    for (int i = 0; i < 64; ++i) {
      char c = hash_.data[i];
      if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
      if (c != wanted_[i]) return false;
    }
    return true;
  }

  FingerprintMatch match_;  // the entry that matched, kept as it closed
  const char* wanted_;  // 64 lower-case hex characters
  Tag tag_[kDepth] = {};
  JsonType type_[kDepth] = {};
  Target target_ = Target::None;
  Tag numberFor_ = Tag::Other;
  bool rootIsObject_ = false;
  bool rootEnded_ = false;
  bool sawEntries_ = false;
  bool addressSeen_ = false;
  bool lengthSeen_ = false;
  bool bad_ = false;
  bool found_ = false;
  int cards_ = 0;
  int firmwares_ = 0;
  Text<16> number_;
  Text<65> hash_;
  Text<112> title_;
  Text<112> firmware_;
};

}  // namespace

FingerprintResult findFingerprint(const char* path, const char* sha256, FingerprintMatch& out) {
  char wanted[65];
  if (!path || !sha256 || std::strlen(sha256) != 64) return FingerprintResult::NotListed;
  for (int i = 0; i < 64; ++i) {
    char c = sha256[i];
    if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return FingerprintResult::NotListed;
    wanted[i] = c;
  }
  wanted[64] = '\0';

  std::FILE* in = std::fopen(path, "rb");
  if (!in) return FingerprintResult::NoFile;
  std::setvbuf(in, nullptr, _IOFBF, 2048);

  FingerprintSink sink(wanted);
  JsonStream json(sink);
  char chunk[512];
  bool good = true;
  bool eof = false;
  while (good) {
    const size_t got = std::fread(chunk, 1, sizeof(chunk), in);
    if (got == 0) {
      eof = true;
      break;
    }
    good = json.feed(chunk, static_cast<int>(got)) && !sink.bad();
    if (good && sink.found() && (sink.settled() || sink.rootEnded())) break;
  }
  const bool readFailed = std::ferror(in) != 0;
  std::fclose(in);
  if (readFailed) return FingerprintResult::NoFile;
  if (!good || sink.bad()) return FingerprintResult::BadFile;
  if (eof && !json.finish()) return FingerprintResult::BadFile;
  if (!sink.sawEntries()) return FingerprintResult::BadFile;
  if (!sink.found()) return FingerprintResult::NotListed;
  out = sink.match();
  return FingerprintResult::Found;
}

}  // namespace cards
