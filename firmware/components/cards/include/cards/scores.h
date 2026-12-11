#pragma once
#include <cstdint>
#include <cstdio>
#include <memory>

namespace cards {

// The stars given to cards, kept on the SD card in scores.txt, one line a card:
//
//   <card id> <tab> <stars>
//
// Stars are 1 to 5; a card that hasn't been given any has no line. The file is meant to be
// read and changed on a computer too, so a space works in place of the tab, a line starting
// with # is a comment, and a line that doesn't make sense is kept as it is and otherwise
// left alone. Cards are known by their catalogue id, which stays the same when the
// catalogue changes; a line for a card the catalogue no longer lists is kept.
constexpr const char* kScoresFile = "wscards/scores.txt";
constexpr int kMaxStars = 5;

// Reads one line (without or with its line break) into `id` and `stars`. False for a
// comment, a blank line, or anything else that isn't an id and a number from 0 to 5.
bool parseScoreLine(const char* line, char* id, int idSize, uint8_t& stars);

// Copies scores.txt from `in` to `out` with `id`'s stars set: its line replaced, added at
// the end, or with 0 dropped. Every other line is copied as it is. `in` may be null when
// there's no file yet. False when `out` can't be written.
bool rewriteScores(std::FILE* in, std::FILE* out, const char* id, uint8_t stars);

// The stars in a scores.txt, looked up by card id. Holds a hash of each id rather than the
// id itself, 8 bytes a card.
class ScoreTable {
 public:
  static constexpr int kMaxScores = 512;

  // Reads the whole file; a null `in` makes an empty table. False when there isn't memory
  // for it, which leaves it empty.
  bool load(std::FILE* in);
  // 0 for a card that has none.
  uint8_t stars(const char* id) const;
  int count() const { return count_; }

 private:
  std::unique_ptr<uint64_t[]> entries_;  // hash << 3 | stars, sorted
  int count_ = 0;
};

}  // namespace cards
