// Runs the firmware's own UF2 validator over real files, to see which ones it would refuse.
//
//   cards_check <folder>
//
// Walks the folder recursively and prints one line for every *.uf2. Exits 1 when a file
// is refused, or when the sectors Uf2Sectors yields don't match what uf2Check counted.
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "cards/io.h"
#include "cards/uf2.h"

namespace {

bool hasSuffix(const std::string& name, const char* suffix) {
  size_t n = std::strlen(suffix);
  if (name.size() < n) return false;
  for (size_t i = 0; i < n; ++i) {
    char c = name[name.size() - n + i];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c != suffix[i]) return false;
  }
  return true;
}

// Adds every *.uf2 under `dir` to `out`.
void collect(const std::string& dir, std::vector<std::string>& out) {
  DIR* d = opendir(dir.c_str());
  if (d == nullptr) {
    std::fprintf(stderr, "can't open %s\n", dir.c_str());
    return;
  }
  while (dirent* e = readdir(d)) {
    std::string name = e->d_name;
    if (name == "." || name == "..") continue;
    std::string path = dir + "/" + name;
    struct stat st;
    if (stat(path.c_str(), &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) {
      collect(path, out);
    } else if (S_ISREG(st.st_mode) && hasSuffix(name, ".uf2")) {
      out.push_back(path);
    }
  }
  closedir(d);
}

const char* baseName(const std::string& path) {
  size_t slash = path.rfind('/');
  return path.c_str() + (slash == std::string::npos ? 0 : slash + 1);
}

struct Totals {
  int files = 0;
  int ok = 0;
  int mismatched = 0;
  int past2Mb = 0;
  uint32_t largestEnd = 0;
  std::map<std::string, int> refused;  // by error text
};

// How many sectors Uf2Sectors yields, or -1 if it failed partway.
int countSectors(cards::FileReader& file, const cards::Uf2Info& info) {
  cards::Uf2Sectors sectors(file, info);
  if (!sectors.rewind()) return -1;
  static uint8_t buffer[cards::kSectorBytes];
  uint32_t address = 0;
  int count = 0;
  for (;;) {
    int r = sectors.next(address, buffer);
    if (r < 0) return -1;
    if (r == 0) return count;
    ++count;
  }
}

void checkFile(const std::string& path, Totals& totals) {
  ++totals.files;
  cards::FileReader file;
  if (!file.open(path.c_str())) {
    std::printf("%s: can't open\n", baseName(path));
    ++totals.refused["can't open"];
    return;
  }
  cards::Uf2Info info;
  cards::Uf2Error error = cards::uf2Check(file, info);
  unsigned kb = (file.size() + 1023) / 1024;
  if (error != cards::Uf2Error::None) {
    const char* text = cards::uf2ErrorText(error);
    std::printf("%s  %uKB  REFUSED: %s (block %u)\n", baseName(path), kb, text, info.errorBlock);
    ++totals.refused[text];
    return;
  }
  ++totals.ok;
  uint32_t spanBytes = info.endAddress - info.firstAddress;
  uint32_t spanSectors = (spanBytes + cards::kSectorBytes - 1) / cards::kSectorBytes;
  bool gaps = spanSectors > info.sectors;
  std::printf("%s  %uKB  ok  blocks=%u first=0x%08X end=0x%08X sectors=%u span=%uKB%s\n",
              baseName(path), kb, info.dataBlocks, info.firstAddress, info.endAddress,
              info.sectors, spanBytes / 1024, gaps ? "  gaps" : "");
  if (info.endAddress > totals.largestEnd) totals.largestEnd = info.endAddress;
  if (info.endAddress > 0x10200000) ++totals.past2Mb;
  int walked = countSectors(file, info);
  if (walked != static_cast<int>(info.sectors)) {
    std::printf("  SECTOR COUNT MISMATCH: check says %u, walk gives %d\n", info.sectors, walked);
    ++totals.mismatched;
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: cards_check <folder>\n");
    return 2;
  }
  std::vector<std::string> paths;
  collect(argv[1], paths);
  std::sort(paths.begin(), paths.end());
  Totals totals;
  for (const std::string& path : paths) checkFile(path, totals);

  int refused = totals.files - totals.ok;
  std::printf("\n%d files, %d ok, %d refused, %d sector count mismatches\n", totals.files,
              totals.ok, refused, totals.mismatched);
  for (const auto& entry : totals.refused) {
    std::printf("  refused: %s x%d\n", entry.first.c_str(), entry.second);
  }
  std::printf("largest end address 0x%08X, %d file(s) reach past 2MB\n", totals.largestEnd,
              totals.past2Mb);
  return (refused > 0 || totals.mismatched > 0) ? 1 : 0;
}
