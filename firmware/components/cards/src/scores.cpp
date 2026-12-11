#include "cards/scores.h"

#include <algorithm>
#include <cstring>
#include <new>

#include "cards/catalog.h"

namespace cards {
namespace {

// Longer than any line this writes; a longer one is copied in pieces and never matched.
constexpr int kLineBytes = 128;

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// FNV-1a, 64 bits: ids in the hundreds never collide in practice.
uint64_t idHash(const char* id) {
  uint64_t h = 1469598103934665603ull;
  for (const char* p = id; *p; ++p) {
    h ^= static_cast<unsigned char>(*p);
    h *= 1099511628211ull;
  }
  return h;
}

uint64_t entryKey(const char* id) { return idHash(id) << 3; }

}  // namespace

bool parseScoreLine(const char* line, char* id, int idSize, uint8_t& stars) {
  if (!line || !id || idSize <= 1) return false;
  const char* p = line;
  while (*p == ' ' || *p == '\t') ++p;
  if (*p == '#' || *p == '\0' || blank(*p)) return false;
  int n = 0;
  while (*p && !blank(*p)) {
    if (n >= idSize - 1) return false;
    id[n++] = *p++;
  }
  id[n] = '\0';
  if (*p != ' ' && *p != '\t') return false;
  while (*p == ' ' || *p == '\t') ++p;
  if (*p < '0' || *p > '0' + kMaxStars) return false;
  const uint8_t value = static_cast<uint8_t>(*p - '0');
  ++p;
  while (*p) {
    if (!blank(*p)) return false;
    ++p;
  }
  stars = value;
  return true;
}

bool rewriteScores(std::FILE* in, std::FILE* out, const char* id, uint8_t stars) {
  if (!out || !id || !id[0]) return false;
  bool ok = true;
  bool lineStart = true;  // the piece read next starts a line
  bool endsLine = true;   // what's been written so far ends with a line break
  char line[kLineBytes];
  while (in && std::fgets(line, sizeof(line), in)) {
    const size_t n = std::strlen(line);
    const bool whole = n > 0 && line[n - 1] == '\n';
    bool drop = false;
    if (lineStart) {
      char lineId[kCardIdLength + 1];
      uint8_t ignored = 0;
      drop = parseScoreLine(line, lineId, sizeof(lineId), ignored) &&
             std::strcmp(lineId, id) == 0;
    }
    if (!drop && n > 0) {
      ok = ok && std::fwrite(line, 1, n, out) == n;
      endsLine = whole;
    }
    lineStart = whole;
  }
  if (in && std::ferror(in)) ok = false;
  if (stars > 0) {
    if (!endsLine) ok = ok && std::fputc('\n', out) != EOF;
    ok = ok && std::fprintf(out, "%s\t%d\n", id, stars > kMaxStars ? kMaxStars : stars) > 0;
  }
  return ok && std::fflush(out) == 0;
}

bool ScoreTable::load(std::FILE* in) {
  entries_.reset();
  count_ = 0;
  if (!in) return true;
  entries_.reset(new (std::nothrow) uint64_t[kMaxScores]);
  if (!entries_) return false;
  char line[kLineBytes];
  bool lineStart = true;
  while (std::fgets(line, sizeof(line), in)) {
    const size_t n = std::strlen(line);
    const bool whole = n > 0 && line[n - 1] == '\n';
    char id[kCardIdLength + 1];
    uint8_t stars = 0;
    if (lineStart && count_ < kMaxScores && parseScoreLine(line, id, sizeof(id), stars) &&
        stars > 0) {
      entries_[count_++] = entryKey(id) | stars;
    }
    lineStart = whole;
  }
  std::sort(entries_.get(), entries_.get() + count_);
  return true;
}

uint8_t ScoreTable::stars(const char* id) const {
  if (!entries_ || count_ == 0 || !id || !id[0]) return 0;
  const uint64_t key = entryKey(id);
  const uint64_t* begin = entries_.get();
  const uint64_t* end = begin + count_;
  // An id given two lines by hand gets the higher score. With the stars in the low bits,
  // that's the biggest entry with this key: the one before the next key.
  const uint64_t* next = std::lower_bound(begin, end, key + 8);
  if (next == begin) return 0;
  const uint64_t found = *(next - 1);
  return (found & ~uint64_t{7}) == key ? static_cast<uint8_t>(found & 7) : 0;
}

}  // namespace cards
