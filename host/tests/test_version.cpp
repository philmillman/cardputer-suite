// The version each firmware shows, against the site's changelog.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "cards/screens.h"
#include "clack/pages.h"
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
  for (size_t at = page.find("<section "); at != std::string::npos;
       at = page.find("<section ", at + 1)) {
    const size_t close = page.find('>', at);
    const size_t id = page.find(" id=\"", at);
    if (close == std::string::npos) break;
    if (id == std::string::npos || id > close) continue;
    const size_t start = id + 5;
    const size_t end = page.find('"', start);
    if (end == std::string::npos) break;
    ids.push_back(page.substr(start, end - start));
  }
  return ids;
}

// A firmware's newest section: the first that's its own (bay-mud-v0.3.1).
std::string newestSection(const std::vector<std::string>& ids, const std::string& release) {
  for (const std::string& id : ids) {
    if (id.compare(0, release.size() + 2, release + "-v") == 0) return id;
  }
  return "";
}

}  // namespace

TEST(version_each_firmware_shows_its_own) {
  CHECK(std::string(ui::kFirmwareVersion) == ui::kBayMudVersion);
  CHECK(std::string(cards::kVersion) == ui::kWorkshopVersion);
  CHECK(std::string(sistra::kVersion) == ui::kSistraVersion);
  CHECK(std::string(clack::kVersion) == ui::kClackputerVersion);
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
                                {"sistra-cardputer", ui::kSistraVersion},
                                {"clackputer", ui::kClackputerVersion}};
  for (const Firmware& f : firmwares) {
    const std::string newest = newestSection(ids, f.release);
    const std::string own = std::string(f.release) + "-v" + f.version;
    if (newest != own) {
      std::printf("  %s %s: its newest changelog section is #%s\n", f.release, f.version,
                  newest.c_str());
    }
    CHECK(newest == own);
  }
  // Every section is one firmware's, and none is there twice.
  for (size_t i = 0; i < ids.size(); ++i) {
    bool known = false;
    for (const Firmware& f : firmwares) {
      known = known || ids[i].compare(0, std::strlen(f.release) + 2,
                                      std::string(f.release) + "-v") == 0;
    }
    if (!known) std::printf("  #%s isn't any firmware's\n", ids[i].c_str());
    CHECK(known);
    for (size_t k = i + 1; k < ids.size(); ++k) CHECK(ids[i] != ids[k]);
  }
  // The flasher's "New in" line points at the newest of all.
  const std::string flasher = readFile("../web/src/index.html");
  CHECK(flasher.find("changes/#" + ids[0] + "\"") != std::string::npos);
}
