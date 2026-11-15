#pragma once
#include <memory>

#include "cards/model.h"

namespace cards {

// The user's own UF2s: <root>/wscards/local/*.uf2. Through stdio and dirent, which work
// the same on the board (root "/sd") and on a desktop.
class LocalFiles {
 public:
  static constexpr int kMaxFiles = 64;

  // Lists the folder in name order, ignoring case, up to kMaxFiles. Takes ".uf2" in
  // either case, and skips hidden files (macOS leaves "._" ones) and names too long to
  // hold. A missing folder gives none. Returns the count.
  int scan(const char* root);
  int count() const { return count_; }
  bool file(int index, LocalFile& out) const;
  // The file's whole path, for opening. False when it doesn't fit or there's no such file.
  bool path(int index, char* out, int size) const;

 private:
  char root_[32] = "";
  std::unique_ptr<LocalFile[]> files_;
  int count_ = 0;
};

}  // namespace cards
