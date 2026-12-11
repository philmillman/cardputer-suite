#pragma once
#include <cstdint>
#include <cstdio>

namespace cards {

// A file to read from, so the code here runs the same over stdio on the board (under /sd)
// and on a desktop, and over memory in tests.
class Reader {
 public:
  virtual ~Reader() = default;
  // The whole length in bytes.
  virtual uint32_t size() const = 0;
  // Moves to `offset` from the start. False when it can't.
  virtual bool seek(uint32_t offset) = 0;
  // Reads up to `length` bytes from the current position. Returns how many were read,
  // 0 at the end, -1 on an error.
  virtual int read(uint8_t* out, int length) = 0;
};

// A Reader over a stdio file.
class FileReader : public Reader {
 public:
  FileReader() = default;
  ~FileReader() override { close(); }
  FileReader(const FileReader&) = delete;
  FileReader& operator=(const FileReader&) = delete;

  bool open(const char* path);
  void close();
  bool isOpen() const { return file_ != nullptr; }

  uint32_t size() const override { return size_; }
  bool seek(uint32_t offset) override;
  int read(uint8_t* out, int length) override;

 private:
  static constexpr int kBufferBytes = 4096;
  std::FILE* file_ = nullptr;
  uint32_t size_ = 0;
};

// A Reader over bytes already in memory, which it doesn't own.
class MemoryReader : public Reader {
 public:
  MemoryReader(const uint8_t* data, uint32_t size) : data_(data), size_(size) {}

  uint32_t size() const override { return size_; }
  bool seek(uint32_t offset) override;
  int read(uint8_t* out, int length) override;

 private:
  const uint8_t* data_;
  uint32_t size_;
  uint32_t position_ = 0;
};

// Puts the file `from` where `to` is, replacing it. FAT won't rename over a file that's
// there, so `to` is removed first.
bool replaceFile(const char* from, const char* to);

// Writes `size` bytes to `path` by way of "<path>.new", so a write that fails part way
// leaves the old file as it was. False when it can't be written or the name won't fit.
bool writeFileReplacing(const char* path, const char* data, uint32_t size);

}  // namespace cards
