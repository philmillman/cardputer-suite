// The version the firmwares show, against the site's changelog.
#include <cstdio>
#include <string>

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

}  // namespace

TEST(version_is_the_same_in_every_firmware) {
  CHECK(std::string(ui::kFirmwareVersion) == ui::kSuiteVersion);
  CHECK(std::string(cards::kVersion) == ui::kSuiteVersion);
  CHECK(std::string(sistra::kVersion) == ui::kSuiteVersion);
}

TEST(version_has_the_newest_section_of_the_changelog) {
  const std::string page = readFile("../web/src/changes/index.html");
  CHECK(!page.empty());
  // The first release section is the newest, and it's this version's.
  const size_t first = page.find("<section class=\"step\" id=\"v");
  CHECK(first != std::string::npos);
  const std::string id = "id=\"v" + std::string(ui::kSuiteVersion) + "\"";
  CHECK(page.find(id) == page.find("id=\"v", first));
  // The flasher's "New in" line points at it.
  const std::string flasher = readFile("../web/src/index.html");
  CHECK(flasher.find("changes/#v" + std::string(ui::kSuiteVersion)) != std::string::npos);
}
