#include "cards/local_files.h"

#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <new>

namespace cards {

int LocalFiles::scan(const char* root) {
  count_ = 0;
  const int rootLength = std::snprintf(root_, sizeof(root_), "%s", root);
  if (rootLength < 0 || rootLength >= static_cast<int>(sizeof(root_))) return 0;
  // Allocated once the first scan needs it, so a board that never lists files doesn't pay.
  if (!files_) files_.reset(new (std::nothrow) LocalFile[kMaxFiles]);
  if (!files_) return 0;

  char folder[96];
  if (std::snprintf(folder, sizeof(folder), "%s/%s", root_, kLocalFolder) >=
      static_cast<int>(sizeof(folder))) {
    return 0;
  }
  DIR* dir = opendir(folder);
  if (!dir) return 0;
  while (dirent* entry = readdir(dir)) {
    const char* name = entry->d_name;
    const size_t length = std::strlen(name);
    // "._" files are what a Mac leaves on a card it wrote to.
    if (length < 5 || length > static_cast<size_t>(LocalFile::kNameLength) || name[0] == '.') {
      continue;
    }
    if (strcasecmp(name + length - 4, ".uf2") != 0) continue;
    char path[160];
    if (std::snprintf(path, sizeof(path), "%s/%s", folder, name) >=
        static_cast<int>(sizeof(path))) {
      continue;
    }
    struct stat info;
    if (stat(path, &info) != 0 || !S_ISREG(info.st_mode)) continue;

    LocalFile entryFile;
    std::snprintf(entryFile.name, sizeof(entryFile.name), "%s", name);
    entryFile.bytes = static_cast<uint32_t>(info.st_size);

    // Keeps the first kMaxFiles in name order, however many there are: an insertion into
    // a sorted list, dropping the last when it's full.
    int at = count_;
    while (at > 0 && strcasecmp(entryFile.name, files_[at - 1].name) < 0) --at;
    if (at >= kMaxFiles) continue;
    const int last = count_ < kMaxFiles ? count_ : kMaxFiles - 1;
    for (int i = last; i > at; --i) files_[i] = files_[i - 1];
    files_[at] = entryFile;
    if (count_ < kMaxFiles) ++count_;
  }
  closedir(dir);
  return count_;
}

bool LocalFiles::file(int index, LocalFile& out) const {
  if (index < 0 || index >= count_) return false;
  out = files_[index];
  return true;
}

bool LocalFiles::path(int index, char* out, int size) const {
  if (index < 0 || index >= count_ || size <= 0) return false;
  const int n = std::snprintf(out, static_cast<size_t>(size), "%s/%s/%s", root_, kLocalFolder,
                              files_[index].name);
  return n >= 0 && n < size;
}

}  // namespace cards
