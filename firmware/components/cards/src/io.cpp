#include "cards/io.h"

#include <cstdio>
#include <cstring>

namespace cards {

bool FileReader::open(const char* path) {
  close();
  file_ = std::fopen(path, "rb");
  if (!file_) return false;
  // A UF2 is read a 512-byte block at a time. With a bigger buffer underneath, the SD card
  // is asked for several sectors at once, which it gives much faster than one by one.
  std::setvbuf(file_, nullptr, _IOFBF, kBufferBytes);
  long end = -1;
  if (std::fseek(file_, 0, SEEK_END) == 0) end = std::ftell(file_);
  if (end < 0 || std::fseek(file_, 0, SEEK_SET) != 0) {
    close();
    return false;
  }
  size_ = static_cast<uint32_t>(end);
  return true;
}

void FileReader::close() {
  if (file_) std::fclose(file_);
  file_ = nullptr;
  size_ = 0;
}

bool FileReader::seek(uint32_t offset) {
  return file_ && std::fseek(file_, static_cast<long>(offset), SEEK_SET) == 0;
}

int FileReader::read(uint8_t* out, int length) {
  if (!file_ || length < 0) return -1;
  const size_t got = std::fread(out, 1, static_cast<size_t>(length), file_);
  if (got == 0 && std::ferror(file_)) return -1;
  return static_cast<int>(got);
}

bool MemoryReader::seek(uint32_t offset) {
  if (offset > size_) return false;
  position_ = offset;
  return true;
}

int MemoryReader::read(uint8_t* out, int length) {
  if (length < 0) return -1;
  const uint32_t left = size_ - position_;
  const uint32_t take = static_cast<uint32_t>(length) < left ? static_cast<uint32_t>(length) : left;
  if (take) std::memcpy(out, data_ + position_, take);
  position_ += take;
  return static_cast<int>(take);
}

bool replaceFile(const char* from, const char* to) {
  std::remove(to);
  return std::rename(from, to) == 0;
}

bool writeFileReplacing(const char* path, const char* data, uint32_t size) {
  char temp[160];
  const int n = std::snprintf(temp, sizeof(temp), "%s.new", path);
  if (n <= 0 || n >= static_cast<int>(sizeof(temp))) return false;
  std::FILE* file = std::fopen(temp, "wb");
  if (!file) return false;
  bool ok = size == 0 || std::fwrite(data, 1, size, file) == size;
  ok = std::fclose(file) == 0 && ok;
  if (!ok) {
    std::remove(temp);
    return false;
  }
  return replaceFile(temp, path);
}

}  // namespace cards
