#pragma once

namespace ui {

constexpr int kCsvMaxFields = 24;
constexpr int kCsvMaxRecord = 1024;  // bytes of field text in one record

// Called once per record with its fields, unquoted. The pointers last only for the call.
// `line` is the record's first line, from 1. Return false to stop reading.
using CsvRecordFn = bool (*)(void* context, const char* const* fields, int count, int line);

// Reads RFC 4180 CSV: fields in double quotes can hold commas, newlines and "" for a quote.
// Takes CRLF or LF, and skips a UTF-8 byte order mark and blank lines. Fields past
// kCsvMaxFields are dropped. Returns the number of records, or -1 if a quote is never
// closed or a record is too long; records before that have already been passed on.
int readCsv(const char* text, int length, CsvRecordFn onRecord, void* context);

}  // namespace ui
