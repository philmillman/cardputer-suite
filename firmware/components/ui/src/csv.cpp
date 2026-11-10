#include "ui/csv.h"

#include <memory>
#include <new>

namespace ui {

int readCsv(const char* text, int length, CsvRecordFn onRecord, void* context) {
  // On the heap: the board's UI task has a small stack, and reading the file already used
  // a good part of it.
  std::unique_ptr<char[]> storage(new (std::nothrow) char[kCsvMaxRecord + kCsvMaxFields]);
  if (!storage) return -1;
  char* buffer = storage.get();
  const char* fields[kCsvMaxFields];
  int i = 0;
  if (length >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
    i = 3;
  }
  int records = 0;
  int line = 1;
  while (i < length) {
    const int recordLine = line;
    int used = 0;
    int count = 0;
    bool more = true;  // another field follows in this record
    bool blank = true;
    while (more) {
      more = false;
      const int start = used;
      bool quoted = false;
      if (i < length && text[i] == '"') {
        quoted = true;
        ++i;
      }
      while (i < length) {
        const char c = text[i];
        if (quoted) {
          if (c == '"') {
            if (i + 1 < length && text[i + 1] == '"') {
              i += 2;
              if (used < kCsvMaxRecord) buffer[used++] = '"';
              else return -1;
              continue;
            }
            quoted = false;
            ++i;
            continue;
          }
          if (c == '\n') ++line;
        } else if (c == ',' || c == '\n' || c == '\r') {
          break;
        }
        if (used >= kCsvMaxRecord) return -1;
        buffer[used++] = c;
        ++i;
      }
      if (quoted) return -1;  // the file ended inside quotes
      if (used > start) blank = false;
      if (count < kCsvMaxFields) {
        buffer[used++] = '\0';
        fields[count++] = buffer + start;
      } else {
        used = start;
      }
      if (i < length && text[i] == ',') {
        ++i;
        more = true;
        blank = false;
      }
    }
    // The end of the record.
    if (i < length && text[i] == '\r') ++i;
    if (i < length && text[i] == '\n') ++i;
    ++line;
    if (blank && count <= 1) continue;
    ++records;
    if (!onRecord(context, fields, count, recordLine)) break;
  }
  return records;
}

}  // namespace ui
