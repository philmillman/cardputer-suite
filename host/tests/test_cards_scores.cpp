#include <cstdio>
#include <cstring>
#include <string>

#include "cards/scores.h"
#include "test.h"

using namespace cards;

namespace {

// A temporary file holding `text`, at its start.
std::FILE* fileWith(const std::string& text) {
  std::FILE* f = std::tmpfile();
  std::fwrite(text.data(), 1, text.size(), f);
  std::rewind(f);
  return f;
}

std::string contents(std::FILE* f) {
  std::string out;
  std::rewind(f);
  char buffer[256];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.append(buffer, n);
  return out;
}

// What rewriteScores makes of `before` for `id` and `stars`.
std::string rewritten(const char* before, const char* id, uint8_t stars, bool noFile = false) {
  std::FILE* in = noFile ? nullptr : fileWith(before);
  std::FILE* out = std::tmpfile();
  CHECK(rewriteScores(in, out, id, stars));
  const std::string text = contents(out);
  if (in) std::fclose(in);
  std::fclose(out);
  return text;
}

}  // namespace

TEST(cards_scores_parse_lines) {
  char id[32];
  uint8_t stars = 9;
  CHECK(parseScoreLine("05_chord_blimey\t4\n", id, sizeof(id), stars));
  CHECK(std::strcmp(id, "05_chord_blimey") == 0);
  CHECK_EQ(stars, 4);
  CHECK(parseScoreLine("00_Simple_MIDI 5", id, sizeof(id), stars));
  CHECK_EQ(stars, 5);
  CHECK(parseScoreLine("  x  \t 1 \r\n", id, sizeof(id), stars));
  CHECK(std::strcmp(id, "x") == 0);
  CHECK_EQ(stars, 1);
  CHECK(parseScoreLine("x\t0\n", id, sizeof(id), stars));
  CHECK_EQ(stars, 0);
  // Not scores.
  CHECK(!parseScoreLine("# my scores\n", id, sizeof(id), stars));
  CHECK(!parseScoreLine("\n", id, sizeof(id), stars));
  CHECK(!parseScoreLine("", id, sizeof(id), stars));
  CHECK(!parseScoreLine("x\n", id, sizeof(id), stars));
  CHECK(!parseScoreLine("x\t6\n", id, sizeof(id), stars));
  CHECK(!parseScoreLine("x\t45\n", id, sizeof(id), stars));
  CHECK(!parseScoreLine("x\tfour\n", id, sizeof(id), stars));
  CHECK(!parseScoreLine("x\t3 good\n", id, sizeof(id), stars));
  // An id too long for the buffer.
  char small[4];
  CHECK(!parseScoreLine("toolong\t3\n", small, sizeof(small), stars));
}

TEST(cards_scores_rewrite_adds_replaces_and_drops) {
  // No file yet.
  CHECK(rewritten("", "a", 3, true) == "a\t3\n");
  // Added after what's there, which is kept as it is, comments and all.
  CHECK(rewritten("# mine\nb 5\n", "a", 2) == "# mine\nb 5\na\t2\n");
  // A file whose last line has no line break gets one.
  CHECK(rewritten("b\t5", "a", 2) == "b\t5\na\t2\n");
  // Replaced: moved to the end, every line for it gone.
  CHECK(rewritten("a\t1\nb\t5\na 4\n", "a", 3) == "b\t5\na\t3\n");
  // Dropped.
  CHECK(rewritten("a\t1\nb\t5\n", "a", 0) == "b\t5\n");
  CHECK(rewritten("", "a", 0, true).empty());
  // An id that only starts the same is another card.
  CHECK(rewritten("ab\t1\n", "a", 0) == "ab\t1\n");
  // Lines it can't make sense of, and cards the catalogue may no longer list, stay.
  CHECK(rewritten("junk here\ngone_card\t4\n", "a", 1) == "junk here\ngone_card\t4\na\t1\n");
  // More than five is five.
  CHECK(rewritten("", "a", 9, true) == "a\t5\n");
}

TEST(cards_scores_rewrite_copies_a_long_line_whole_and_never_matches_inside_it) {
  // Read 127 characters at a time, the line's second piece looks like a's line.
  const std::string longLine = std::string(127, 'x') + "a\t3\n";
  CHECK(rewritten(longLine.c_str(), "a", 0) == longLine);
}

TEST(cards_scores_table_looks_up_by_id) {
  ScoreTable table;
  std::FILE* f = fileWith("# c\n05_chord_blimey\t4\n00_Simple_MIDI 1\nbad line\nzero\t0\n"
                          "dup\t2\ndup\t5\n");
  CHECK(table.load(f));
  std::fclose(f);
  CHECK_EQ(table.count(), 4);
  CHECK_EQ(table.stars("05_chord_blimey"), 4);
  CHECK_EQ(table.stars("00_Simple_MIDI"), 1);
  CHECK_EQ(table.stars("zero"), 0);
  CHECK_EQ(table.stars("dup"), 5);  // two lines by hand: the higher
  CHECK_EQ(table.stars("missing"), 0);
  CHECK_EQ(table.stars(""), 0);
}

TEST(cards_scores_table_without_a_file_is_empty) {
  ScoreTable table;
  CHECK(table.load(nullptr));
  CHECK_EQ(table.count(), 0);
  CHECK_EQ(table.stars("a"), 0);
}

TEST(cards_scores_table_holds_its_most_and_ignores_the_rest) {
  std::string text;
  for (int i = 0; i < ScoreTable::kMaxScores + 10; ++i) {
    text += "card" + std::to_string(i) + "\t" + std::to_string(i % 5 + 1) + "\n";
  }
  ScoreTable table;
  std::FILE* f = fileWith(text);
  CHECK(table.load(f));
  std::fclose(f);
  CHECK_EQ(table.count(), ScoreTable::kMaxScores);
  CHECK_EQ(table.stars("card0"), 1);
  CHECK_EQ(table.stars("card511"), 2);
  CHECK_EQ(table.stars("card512"), 0);
}
