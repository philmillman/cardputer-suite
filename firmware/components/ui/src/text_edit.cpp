#include "ui/text_edit.h"

#include <cstring>
#include <new>

namespace ui {

bool TextEdit::begin(const char* text, int capacity, int columns) {
  release();
  capacity_ = capacity > 0 ? capacity : 1;
  columns_ = columns > 0 ? columns : 1;
  text_.reset(new (std::nothrow) char[static_cast<size_t>(capacity_) + 1]);
  if (!text_) {
    capacity_ = 0;
    return false;
  }
  const int n = text ? static_cast<int>(std::strlen(text)) : 0;
  length_ = n < capacity_ ? n : capacity_;
  if (length_ > 0) std::memcpy(text_.get(), text, static_cast<size_t>(length_));
  text_[length_] = '\0';
  cursor_ = length_;
  goal_ = -1;
  changed_ = false;
  return true;
}

void TextEdit::release() {
  text_.reset();
  length_ = 0;
  capacity_ = 0;
  cursor_ = 0;
  goal_ = -1;
  changed_ = false;
}

bool TextEdit::insert(char c) {
  if (!text_ || length_ >= capacity_) return false;
  if (c != '\n' && (c < 0x20 || c > 0x7E)) return false;
  char* t = text_.get();
  std::memmove(t + cursor_ + 1, t + cursor_, static_cast<size_t>(length_ - cursor_ + 1));
  t[cursor_] = c;
  ++length_;
  ++cursor_;
  goal_ = -1;
  changed_ = true;
  return true;
}

bool TextEdit::backspace() {
  if (!text_ || cursor_ == 0) return false;
  char* t = text_.get();
  std::memmove(t + cursor_ - 1, t + cursor_, static_cast<size_t>(length_ - cursor_ + 1));
  --length_;
  --cursor_;
  goal_ = -1;
  changed_ = true;
  return true;
}

void TextEdit::left() {
  if (cursor_ > 0) --cursor_;
  goal_ = -1;
}

void TextEdit::right() {
  if (cursor_ < length_) ++cursor_;
  goal_ = -1;
}

TextEdit::Row TextEdit::rowFrom(int start) const {
  const char* t = text();
  Row row;
  row.start = start;
  int end = start;
  while (end < length_ && t[end] != '\n') ++end;
  const int n = end - start;
  if (n <= columns_) {
    row.length = n;
    row.last = end == length_;
    row.next = row.last ? length_ : end + 1;
    return row;
  }
  // After the last space that leaves the row no longer than the width, else mid-word.
  int cut = columns_;
  while (cut > 0 && t[start + cut] != ' ') --cut;
  if (cut == 0) {
    row.length = columns_;
    row.next = start + columns_;
  } else {
    row.length = cut;
    row.next = start + cut + 1;
  }
  return row;
}

bool TextEdit::rowAt(int index, Row& row) const {
  if (index < 0) return false;
  Row r = rowFrom(0);
  for (int i = 0; i < index; ++i) {
    if (r.last) return false;
    r = rowFrom(r.next);
  }
  row = r;
  return true;
}

int TextEdit::rowCount() const {
  int n = 1;
  for (Row r = rowFrom(0); !r.last; r = rowFrom(r.next)) ++n;
  return n;
}

void TextEdit::cursorAt(int& row, int& column) const {
  int index = 0;
  Row r = rowFrom(0);
  while (!r.last && cursor_ >= r.next) {
    r = rowFrom(r.next);
    ++index;
  }
  row = index;
  column = cursor_ - r.start;
}

void TextEdit::moveToRow(int index, int column) {
  Row r;
  if (!rowAt(index, r)) return;
  const int last = lastColumn(r);
  cursor_ = r.start + (column < last ? column : last);
}

void TextEdit::up() {
  int row, column;
  cursorAt(row, column);
  if (goal_ < 0) goal_ = column;
  if (row == 0) {
    cursor_ = 0;
    return;
  }
  moveToRow(row - 1, goal_);
}

void TextEdit::down() {
  int row, column;
  cursorAt(row, column);
  if (goal_ < 0) goal_ = column;
  Row r;
  if (!rowAt(row + 1, r)) {
    cursor_ = length_;
    return;
  }
  moveToRow(row + 1, goal_);
}

void TextEdit::home() {
  int row, column;
  cursorAt(row, column);
  cursor_ -= column;
  goal_ = -1;
}

void TextEdit::end() {
  int row, column;
  cursorAt(row, column);
  Row r;
  rowAt(row, r);
  cursor_ = r.start + lastColumn(r);
  goal_ = -1;
}

}  // namespace ui
