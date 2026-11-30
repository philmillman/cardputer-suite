// The version each firmware shows, against the site's changelog.
#include <cstdio>
#include <string>
#include <vector>

#include "cards/screens.h"
#include "sistra/system_page.h"
#include "test.h"
#include "ui/screens.h"
#include "ui/version.h"

namespace {

std::string readFile(const char* path) {
  std::string out;
  FILE* f = std::fopen(path, "rb");
  if (!f) return out;
  char buffer[4096];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.append(buffer, n);
  std::fclose(f);
  return out;
}

// The section ids on the changelog page, in the order they're on it.
std::vector<std::string> sectionIds(const std::string& page) {
  std::vector<std::string> ids;
  const std::string tag = "<section class=\"step\" id=\"";
  for (size_t at = page.find(tag); at != std::string::npos; at = page.find(tag, at + 1)) {
    const size_t start = at + tag.size();
    const size_t end = page.find('"', start);
    if (end == std::string::npos) break;
    ids.push_back(page.substr(start, end - start));
  }
  return ids;
}

// A firmware's newest section: the first that's its own (bay-mud-v0.3.1) or one from when
// the three shared a version (v0.3.0).
std::string newestSection(const std::vector<std::string>& ids, const std::string& release) {
  for (const std::string& id : ids) {
    if (id.compare(0, release.size() + 2, release + "-v") == 0) return id;
    if (id.size() > 1 && id[0] == 'v' && id[1] >= '0' && id[1] <= '9') return id;
  }
  return "";
}

}  // namespace

TEST(version_each_firmware_shows_its_own) {
  CHECK(std::string(ui::kFirmwareVersion) == ui::kBayMudVersion);
  CHECK(std::string(cards::kVersion) == ui::kWorkshopVersion);
  CHECK(std::string(sistra::kVersion) == ui::kSistraVersion);
}

TEST(version_each_firmware_has_the_newest_section_of_its_changelog) {
  const std::string page = readFile("../web/src/changes/index.html");
  CHECK(!page.empty());
  const std::vector<std::string> ids = sectionIds(page);
  CHECK(!ids.empty());
  struct Firmware {
    const char* release;
    const char* version;
  };
  const Firmware firmwares[] = {{"bay-mud", ui::kBayMudVersion},
                                {"workshop-cardputer", ui::kWorkshopVersion},
                                {"sistra-cardputer", ui::kSistraVersion}};
  for (const Firmware& f : firmwares) {
    const std::string newest = newestSection(ids, f.release);
    const std::string own = std::string(f.release) + "-v" + f.version;
    const std::string shared = std::string("v") + f.version;
    if (newest != own && newest != shared) {
      std::printf("  %s %s: its newest changelog section is #%s\n", f.release, f.version,
                  newest.c_str());
    }
    CHECK(newest == own || newest == shared);
  }
  // Every id is one or the other, and none is there twice.
  for (size_t i = 0; i < ids.size(); ++i) {
    for (size_t k = i + 1; k < ids.size(); ++k) CHECK(ids[i] != ids[k]);
  }
  // The flasher's "New in" line points at the newest of all.
  const std::string flasher = readFile("../web/src/index.html");
  CHECK(flasher.find("changes/#" + ids[0] + "\"") != std::string::npos);
}
