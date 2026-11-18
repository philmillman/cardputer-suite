// Sistra Cardputer's screens, driven by key scripts against a fake board.
#include <cstring>
#include <memory>
#include <string>

#include "../tools/fake_sistra.h"
#include "../tools/fake_system.h"
#include "../tools/key_script.h"
#include "sistra/samples_screen.h"
#include "sistra/system_page.h"
#include "test.h"
#include "ui/app.h"
#include "ui/canvas.h"

namespace {

struct Target : sistra::SampleTarget {
  void assignSample(const char* path, uint16_t rate, ui::App&) override {
    assigned = path;
    assignedRate = rate;
  }
  const char* targetName() const override { return "Track 1"; }
  std::string assigned;
  uint16_t assignedRate = 0;
};

struct SamplesRig {
  SamplesRig() : samples(fake), app(system, {sistra::kBadge, false, true}) {
    fillCard(fake);
    samples.setTarget(&target);
    app.addPage(&samples);
    app.tick(now);
  }
  void keys(const char* script) {
    for (const ui::RawKey& k : parseKeys(script)) {
      app.handleKey(k);
      now += 50;
      app.tick(now);
    }
  }
  void draw() { app.draw(canvas); }

  FakeSistra fake;
  FakeSystem system;
  Target target;
  sistra::SamplesScreen samples;
  ui::App app;
  ui::Canvas canvas;
  uint32_t now = 1000;
};

}  // namespace

TEST(sistra_samples_lists_folders_first_and_only_wavs) {
  auto rig = std::make_unique<SamplesRig>();
  rig->draw();
  // drums/, textures/, then field stem, voice memo 14; notes.txt is left out.
  rig->keys("enter");
  CHECK(std::strcmp(rig->samples.folder(), "drums") == 0);
  rig->keys("back");
  CHECK(std::strcmp(rig->samples.folder(), "") == 0);
  rig->keys("down down enter");  // "field stem.wav"
  CHECK_EQ(rig->fake.imports, 1);
  CHECK(rig->fake.lastImport == "field stem.wav");
}

TEST(sistra_samples_loads_then_plays_and_plays_again_without_loading) {
  auto rig = std::make_unique<SamplesRig>();
  rig->keys("enter enter");  // drums/hat closed.wav, first after the sort
  CHECK_EQ(rig->fake.imports, 1);
  CHECK(rig->fake.lastImport == "drums/hat closed.wav");
  CHECK_EQ(rig->fake.previews, 1);
  CHECK(rig->fake.lastPreview.frames > 0);
  CHECK_EQ(rig->fake.lastPreview.rate, 32000);
  rig->keys("enter");
  CHECK_EQ(rig->fake.imports, 1);
  CHECK_EQ(rig->fake.previews, 2);
  rig->keys("space");
  CHECK(rig->fake.stops >= 1);
}

TEST(sistra_samples_half_rate_is_a_separate_load) {
  auto rig = std::make_unique<SamplesRig>();
  rig->keys("enter enter q enter");
  CHECK_EQ(rig->fake.imports, 2);
  CHECK_EQ(rig->fake.lastPreview.rate, 16000);
  CHECK_EQ(rig->fake.pool().count(), 2);
}

TEST(sistra_samples_shift_enter_assigns_to_the_track) {
  auto rig = std::make_unique<SamplesRig>();
  rig->keys("enter down senter");
  CHECK(rig->target.assigned == "drums/hat open.wav");
  CHECK_EQ(rig->target.assignedRate, 32000);
  CHECK_EQ(rig->fake.previews, 0);
}

TEST(sistra_samples_waits_for_a_load_in_progress) {
  auto rig = std::make_unique<SamplesRig>();
  rig->fake.holdJobs = true;
  rig->keys("enter enter");
  CHECK_EQ(rig->fake.imports, 1);
  rig->keys("down enter");
  CHECK_EQ(rig->fake.imports, 1);  // "Still loading"
  rig->draw();
  CHECK_EQ(rig->fake.previews, 0);
}

TEST(sistra_samples_says_when_theres_no_card) {
  auto rig = std::make_unique<SamplesRig>();
  rig->fake.sd = false;
  rig->samples.refresh();
  rig->keys("enter");
  CHECK_EQ(rig->fake.imports, 0);
  rig->draw();
}

TEST(sistra_samples_a_bad_file_says_so) {
  auto rig = std::make_unique<SamplesRig>();
  rig->fake.addFile("broken.wav", std::vector<uint8_t>(30, 0));
  rig->samples.refresh();
  rig->keys("down down enter");  // broken.wav sorts first of the files
  CHECK(rig->fake.lastImport == "broken.wav");
  CHECK_EQ(rig->fake.previews, 0);
}
