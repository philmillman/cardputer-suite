// The demo projects in ../demos, which the SD card page copies to cards, still open in the
// firmwares, and their samples are there. `make demos` makes them; these catch a format
// change that would leave them behind.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "seq/project.h"
#include "seq/project_io.h"
#include "sistra/project.h"
#include "sistra/project_io.h"
#include "test.h"

namespace {

std::vector<uint8_t> demoFile(const char* path) {
  std::vector<uint8_t> out;
  FILE* f = std::fopen((std::string("../demos/") + path).c_str(), "rb");
  if (!f) return out;
  uint8_t buffer[4096];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.insert(out.end(), buffer, buffer + n);
  std::fclose(f);
  return out;
}

}  // namespace

TEST(demos_bay_mud_demo_opens) {
  const std::vector<uint8_t> bytes = demoFile("baymud/projects/Bay Mud demo.mud");
  CHECK(!bytes.empty());
  auto p = std::make_unique<seq::Project>();
  CHECK(seq::decodeProject(bytes.data(), static_cast<int>(bytes.size()), p.get()));
  CHECK(p->steps.size() > 0);
  CHECK_EQ(p->chainLength, 2);
}

TEST(demos_sistra_demo_opens_with_its_samples) {
  const std::vector<uint8_t> bytes = demoFile("sistra/projects/demo.sis");
  CHECK(!bytes.empty());
  auto p = std::make_unique<sistra::Project>();
  CHECK(sistra::decodeProject(bytes.data(), static_cast<int>(bytes.size()), p.get()));
  CHECK(std::strcmp(p->name, "demo") == 0);
  int samples = 0;
  for (const sistra::SampleSlot& s : p->samples) {
    if (!s.used()) continue;
    ++samples;
    CHECK(!demoFile((std::string("samples/") + s.path).c_str()).empty());
  }
  CHECK_EQ(samples, 8);
}
