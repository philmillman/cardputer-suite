#include <cstring>
#include <string>
#include <vector>

#include "test.h"
#include "ui/text_edit.h"

using ui::TextEdit;

namespace {

// Each row as shown, as text.
std::vector<std::string> rows(const TextEdit& e) {
  std::vector<std::string> out;
  TextEdit::Row r;
  for (int i = 0; e.rowAt(i, r); ++i) {
    out.emplace_back(e.text() + r.start, static_cast<size_t>(r.length));
    if (r.last) break;
  }
  return out;
}

void typeText(TextEdit& e, const char* text) {
  for (const char* p = text; *p; ++p) e.insert(*p);
}

}  // namespace

TEST(text_edit_begin_holds_the_text_with_the_cursor_at_its_end) {
  TextEdit e;
  CHECK(!e.active());
  CHECK(e.begin("hello", 100, 10));
  CHECK(e.active());
  CHECK(std::strcmp(e.text(), "hello") == 0);
  CHECK_EQ(e.length(), 5);
  CHECK_EQ(e.cursor(), 5);
  CHECK(!e.changed());
  // Longer than it can hold: cut.
  CHECK(e.begin("abcdef", 4, 10));
  CHECK(std::strcmp(e.text(), "abcd") == 0);
  e.release();
  CHECK(!e.active());
  CHECK_EQ(e.length(), 0);
  CHECK(std::strcmp(e.text(), "") == 0);
}

TEST(text_edit_types_and_rubs_out_at_the_cursor) {
  TextEdit e;
  e.begin("", 100, 10);
  typeText(e, "held");
  CHECK(e.changed());
  e.left();
  e.left();
  e.insert('l');
  CHECK(std::strcmp(e.text(), "helld") == 0);
  CHECK_EQ(e.cursor(), 3);
  e.backspace();
  e.backspace();
  CHECK(std::strcmp(e.text(), "hld") == 0);
  CHECK_EQ(e.cursor(), 1);
  // Only printable characters and line breaks.
  CHECK(!e.insert('\t'));
  CHECK(!e.insert('\x7f'));
  CHECK(e.insert('\n'));
  CHECK(std::strcmp(e.text(), "h\nld") == 0);
  // Rubbing out a line break joins the lines.
  e.backspace();
  CHECK(std::strcmp(e.text(), "hld") == 0);
  e.home();
  CHECK(!e.backspace());
  e.left();
  CHECK_EQ(e.cursor(), 0);
  e.end();
  e.right();
  CHECK_EQ(e.cursor(), 3);
}

TEST(text_edit_stops_when_full) {
  TextEdit e;
  e.begin("abc", 4, 10);
  CHECK(e.insert('d'));
  CHECK(!e.insert('e'));
  CHECK(!e.insert('\n'));
  CHECK(std::strcmp(e.text(), "abcd") == 0);
  e.backspace();
  CHECK(e.insert('\n'));
}

TEST(text_edit_rows_wrap_at_spaces_and_break_at_line_breaks) {
  TextEdit e;
  e.begin("the quick brown fox\njumps\n\nover", 100, 10);
  CHECK(rows(e) == (std::vector<std::string>{"the quick", "brown fox", "jumps", "", "over"}));
  CHECK_EQ(e.rowCount(), 5);
  // A word longer than a row is cut inside it.
  e.begin("abcdefghijklmnopqrstuvwxyz", 100, 10);
  CHECK(rows(e) == (std::vector<std::string>{"abcdefghij", "klmnopqrst", "uvwxyz"}));
  // Exactly a row's worth is one row.
  e.begin("abcdefghij", 100, 10);
  CHECK(rows(e) == (std::vector<std::string>{"abcdefghij"}));
  // Nothing at all is one empty row, and so is what follows a last line break.
  e.begin("", 100, 10);
  CHECK(rows(e) == (std::vector<std::string>{""}));
  e.begin("one\n", 100, 10);
  CHECK(rows(e) == (std::vector<std::string>{"one", ""}));
  // Only the one space at a soft break goes; more show on the next row.
  e.begin("aaaa bbbbb  cc", 100, 10);
  CHECK(rows(e) == (std::vector<std::string>{"aaaa bbbbb", " cc"}));
}

TEST(text_edit_cursor_position_as_shown) {
  TextEdit e;
  e.begin("the quick brown fox", 100, 10);
  int row, column;
  e.cursorAt(row, column);
  CHECK_EQ(row, 1);
  CHECK_EQ(column, 9);
  // On the space a soft break ate: the end of the row above.
  for (int i = 0; i < 10; ++i) e.left();
  CHECK_EQ(e.cursor(), 9);
  e.cursorAt(row, column);
  CHECK_EQ(row, 0);
  CHECK_EQ(column, 9);
  e.right();
  e.cursorAt(row, column);
  CHECK_EQ(row, 1);
  CHECK_EQ(column, 0);
  // After a last line break: the empty row under it.
  e.begin("one\n", 100, 10);
  e.cursorAt(row, column);
  CHECK_EQ(row, 1);
  CHECK_EQ(column, 0);
  // A word cut mid-way: its next character starts the next row.
  e.begin("abcdefghijkl", 100, 10);
  e.home();
  e.cursorAt(row, column);
  CHECK_EQ(row, 1);
  CHECK_EQ(column, 0);
  CHECK_EQ(e.cursor(), 10);
}

TEST(text_edit_up_and_down_keep_their_column) {
  TextEdit e;
  e.begin("long line here\nab\nanother long", 100, 20);
  // On "another long", at column 10.
  e.home();
  for (int i = 0; i < 10; ++i) e.right();
  e.up();  // "ab" is shorter: its end
  int row, column;
  e.cursorAt(row, column);
  CHECK_EQ(row, 1);
  CHECK_EQ(column, 2);
  e.up();  // back out to column 10
  e.cursorAt(row, column);
  CHECK_EQ(row, 0);
  CHECK_EQ(column, 10);
  e.down();
  e.down();
  e.cursorAt(row, column);
  CHECK_EQ(row, 2);
  CHECK_EQ(column, 10);
  // Past the last row: the end. Past the first: the start.
  e.down();
  CHECK_EQ(e.cursor(), e.length());
  e.up();
  e.up();
  e.up();
  e.up();
  CHECK_EQ(e.cursor(), 0);
}

TEST(text_edit_up_and_down_over_wrapped_rows) {
  TextEdit e;
  // Rows: "the quick", "brown fox", "jumps".
  e.begin("the quick brown fox jumps", 100, 10);
  e.up();  // from the end of "jumps", column 5
  int row, column;
  e.cursorAt(row, column);
  CHECK_EQ(row, 1);
  CHECK_EQ(column, 5);
  CHECK_EQ(e.text()[e.cursor()], ' ');
  e.up();
  e.cursorAt(row, column);
  CHECK_EQ(row, 0);
  CHECK_EQ(column, 5);
  // A row cut inside a word ends a character early: its last place is the next row's first.
  e.begin("abcdefghijklmn", 100, 10);
  e.up();
  e.end();
  e.cursorAt(row, column);
  CHECK_EQ(row, 0);
  CHECK_EQ(column, 9);
}
