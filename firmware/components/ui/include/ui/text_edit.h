#pragma once
#include <memory>

namespace ui {

// Text being edited a character at a time, with a cursor that moves over it as it's shown:
// in rows of at most `columns` characters, broken after a space where a line is too long
// (or inside a word that has no space to break at), and at every '\n'. It does no drawing;
// a screen asks it for its rows and where the cursor is.
//
// A soft break eats the one space it's made at, which shows as the end of the row above.
// Text that ends in '\n' has an empty row after it, for the cursor.
class TextEdit {
 public:
  // One row as shown: the characters [start, start + length), and where the next row starts.
  struct Row {
    int start = 0;
    int length = 0;
    int next = 0;
    bool last = false;
  };

  // Holds `text` and makes room for up to `capacity` characters. The cursor goes to the
  // end. False when there isn't the memory; text longer than `capacity` is cut.
  bool begin(const char* text, int capacity, int columns);
  // Lets the memory go.
  void release();
  bool active() const { return text_ != nullptr; }

  const char* text() const { return text_ ? text_.get() : ""; }
  int length() const { return length_; }
  int capacity() const { return capacity_; }
  int columns() const { return columns_; }
  // A character in the text, from 0 to length().
  int cursor() const { return cursor_; }
  // Something has been typed or rubbed out since begin().
  bool changed() const { return changed_; }

  // Types a printable character or '\n' at the cursor. False when it's full or `c` is
  // neither.
  bool insert(char c);
  // Rubs out the character before the cursor, a line break joining two lines. False at the
  // start.
  bool backspace();
  void left();
  void right();
  // The row above or below, as near the column the cursor was last put in as it can.
  void up();
  void down();
  void home();
  void end();

  // The rows, from the first: `row` is filled when there's one at `index`.
  bool rowAt(int index, Row& row) const;
  int rowCount() const;
  // Where the cursor is as shown.
  void cursorAt(int& row, int& column) const;

 private:
  // The row that starts at `start`.
  Row rowFrom(int start) const;
  // The last place on `row` the cursor can be: a row cut inside a word has its last place
  // on the row below.
  static int lastColumn(const Row& row) {
    return row.last || row.next > row.start + row.length ? row.length : row.length - 1;
  }
  // Puts the cursor on `row` at `column`, or that row's end.
  void moveToRow(int row, int column);

  std::unique_ptr<char[]> text_;
  int length_ = 0;
  int capacity_ = 0;
  int columns_ = 1;
  int cursor_ = 0;
  int goal_ = -1;  // the column up and down aim for; -1 for where the cursor is
  bool changed_ = false;
};

}  // namespace ui
