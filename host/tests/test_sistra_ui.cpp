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
  SamplesRig() : samples(fake), app(system, {sistra::kBadge, false, true, ui::Manual::Sistra}) {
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
  rig->keys("enter enter q q enter");
  CHECK_EQ(rig->fake.imports, 2);
  CHECK_EQ(rig->fake.lastPreview.rate, 16000);
  CHECK_EQ(rig->fake.pool().count(), 2);
}

TEST(sistra_samples_q_goes_from_32k_to_24k_to_16k_to_adpcm_and_round) {
  auto rig = std::make_unique<SamplesRig>();
  rig->keys("enter enter q enter");
  CHECK_EQ(rig->fake.lastPreview.rate, 24000);
  rig->keys("q q q enter");
  CHECK_EQ(rig->fake.lastPreview.rate, 32000);
  // 32kHz was already loaded, so only 24kHz was a new copy.
  CHECK_EQ(rig->fake.imports, 2);
}

TEST(sistra_samples_adpcm_is_a_separate_load_that_plays) {
  auto rig = std::make_unique<SamplesRig>();
  rig->keys("enter enter q q q");
  CHECK_EQ(rig->samples.rate(), 32000 | sistra::kAdpcmBit);
  static ui::Canvas canvas;
  rig->app.draw(canvas);  // the toast and the ADP pill fit
  rig->keys("enter");
  CHECK_EQ(rig->fake.imports, 2);
  CHECK_EQ(rig->fake.pool().count(), 2);
  // It plays from its blocks, at 32kHz.
  CHECK(rig->fake.lastPreview.blocks != nullptr);
  CHECK(rig->fake.lastPreview.data == nullptr);
  CHECK_EQ(rig->fake.lastPreview.rate, 32000);
  CHECK(ui::Canvas::textWidth("New loads: ADPCM, 4x long, some hiss", ui::Font::Small) + 16 <=
        240);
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

// ---- The pages, with Studio ----

#include "../tools/sistra_render.h"

namespace {

std::unique_ptr<sistra_render::Rig> demoRig() {
  auto rig = std::make_unique<sistra_render::Rig>();
  fillDemo(*rig->fake, rig->studio);
  rig->tick();
  return rig;
}

int countCommands(FakeSistra& fake, sistra::PlayerCommand::Type type) {
  int n = 0;
  for (const auto& c : fake.commands) n += c.type == type ? 1 : 0;
  return n;
}

}  // namespace

TEST(sistra_demo_samples_resolve_after_loading) {
  auto rig = demoRig();
  CHECK(rig->fake->slotLoads == 1);
  // Every track with a sample can play it now.
  for (int t = 0; t < 7; ++t) CHECK(rig->studio.sampleOf(t).loaded());
  CHECK(!rig->studio.sampleOf(7).loaded());
  // The glass is kept as ADPCM.
  CHECK(rig->studio.sampleOf(6).blocks != nullptr);
  CHECK_EQ(rig->studio.sampleOf(6).rate, 32000);
}

TEST(sistra_steps_toggle_edit_and_lock) {
  auto rig = demoRig();
  rig->keys("fn+2 ] ] ] ] ] ] ] right enter");  // track 8, step 2
  CHECK_EQ(rig->studio.track(), 7);
  const sistra::Step* s = rig->fake->project().steps.find(0, 7, 1);
  CHECK(s != nullptr);
  rig->keys("v = = binc");
  CHECK_EQ(rig->fake->project().steps.find(0, 7, 1)->velocity, 112);
  rig->keys("x = = = = =");
  CHECK_EQ(rig->fake->project().steps.find(0, 7, 1)->ratchet, 4);
  rig->keys("l =");  // a cutoff lock, one up from the track's own
  CHECK_EQ(rig->fake->project().locks.get(0, 7, 1, sistra::Param::Cutoff), 127);
  rig->keys("l dec");  // resonance
  CHECK_EQ(rig->fake->project().locks.get(0, 7, 1, sistra::Param::Resonance), 0);
  rig->keys("d");
  CHECK_EQ(rig->fake->project().locks.get(0, 7, 1, sistra::Param::Resonance), -1);
  rig->keys("enter");  // off again, locks and all
  CHECK(rig->fake->project().steps.find(0, 7, 1) == nullptr);
  CHECK(!rig->fake->project().locks.any(0, 7, 1));
  rig->keys("k binc");
  CHECK_EQ(rig->fake->project().lengths[0][7], 32);
  rig->keys("z dec");
  CHECK_EQ(rig->fake->project().tracks[7].stepTicks, 16);
}

TEST(sistra_patterns_mute_queue_and_open_steps) {
  auto rig = demoRig();
  rig->keys("down m");
  CHECK(rig->fake->project().tracks[1].muted);
  rig->keys("right s");
  CHECK(rig->fake->project().tracks[9].solo);
  rig->keys("space =");
  CHECK(rig->fake->player().playing());
  CHECK_EQ(rig->fake->player().queuedPattern(), 1);
  rig->keys("enter");
  CHECK_EQ(rig->app.page(), sistra::kStepsPage);
}

TEST(sistra_pads_play_and_record) {
  auto rig = demoRig();
  rig->keys("p 2");
  CHECK_EQ(countCommands(*rig->fake, sistra::PlayerCommand::PadOn), 1);
  ui::RawKey up;
  up.key = '2';
  up.pressed = false;
  rig->app.handleKey(up);
  CHECK_EQ(countCommands(*rig->fake, sistra::PlayerCommand::PadOff), 1);
  // Recording while it plays: the pad lands on the nearest step.
  rig->keys("enter space");
  CHECK(rig->studio.recording());
  rig->fake->run(250 * 5 / 2);  // about 2.5 sixteenths at 92 BPM... the step nearest
  rig->keys("i");
  int made = 0;
  for (int s = 0; s < 16; ++s) made += rig->fake->project().steps.find(0, 15, s) ? 1 : 0;
  CHECK_EQ(made, 1);
}

TEST(sistra_sound_edits_the_track) {
  auto rig = demoRig();
  rig->keys("fn+3 down =");
  CHECK_EQ(rig->fake->project().tracks[0].sound.pitch, 1);
  rig->keys("up enter");
  CHECK_EQ(rig->app.page(), sistra::kSamplesPage);
}

TEST(sistra_samples_shift_enter_puts_it_on_the_track) {
  auto rig = demoRig();
  rig->studio.selectTrack(9);
  rig->keys("fn+4 enter down senter");  // drums/hat open
  const sistra::Project& p = rig->fake->project();
  const uint8_t slot = p.tracks[9].sound.sample;
  CHECK(slot < sistra::kProjectSamples);
  CHECK(std::strcmp(p.samples[slot].path, "drums/hat open.wav") == 0);
  CHECK(rig->studio.sampleOf(9).data != nullptr);
}

TEST(sistra_project_saves_opens_and_autosaves) {
  auto rig = demoRig();
  // Save as "tide": the text entry types the name.
  rig->keys("fn+7 down down down down down down down down down enter");  // Save as
  rig->keys("t i d e enter");
  CHECK(rig->fake->projects.count("tide") == 1);
  CHECK(std::strcmp(rig->studio.name(), "tide") == 0);
  // A change, then the working copy a few seconds later.
  const int before = rig->fake->writes;
  rig->keys("fn+1 m");
  rig->now += 4000;
  rig->tick();
  CHECK(rig->fake->writes > before);
  // New, then open "tide" again.
  rig->studio.newProject();
  CHECK_EQ(rig->fake->project().steps.size(), 0);
  rig->keys("fn+7 down enter");  // Open, the row after Save as
  rig->keys("enter");             // "tide", the only one
  CHECK(rig->fake->project().steps.size() > 0);
  CHECK(std::strcmp(rig->studio.name(), "tide") == 0);
}

TEST(sistra_project_chain_from_text) {
  auto rig = demoRig();
  rig->keys("fn+7 down down down down down enter");
  rig->keys("1 space 1 space 2 space 4 enter");
  const sistra::Project& p = rig->fake->project();
  CHECK_EQ(p.chainLength, 3);
  CHECK_EQ(p.chain[0].pattern, 0);
  CHECK_EQ(p.chain[0].repeats, 2);
  CHECK_EQ(p.chain[2].pattern, 3);
}

TEST(sistra_studio_begins_from_the_working_copy) {
  auto rig = demoRig();
  rig->studio.save("harbour");
  auto again = std::make_unique<sistra_render::Rig>();
  fillCard(*again->fake);
  again->fake->projects = rig->fake->projects;
  again->studio.begin();
  again->tick();
  CHECK_EQ(again->fake->slotLoads, 1);
  CHECK(std::strcmp(again->studio.name(), "harbour") == 0);
  CHECK(again->studio.sampleOf(0).data != nullptr);
}

TEST(sistra_mixer_levels_and_fx) {
  auto rig = demoRig();
  rig->keys("fn+6 right dec dec m");
  CHECK_EQ(rig->fake->project().tracks[1].sound.level, 92);
  CHECK(rig->fake->project().tracks[1].muted);
  rig->keys("down down =");
  CHECK_EQ(rig->fake->project().mix.delaySync, 4);
}

// ---- Recording ----

TEST(sistra_capture_waits_for_sound_and_stops_at_a_minute) {
  auto c = std::make_unique<sistra::Capture>();
  int16_t quiet[sistra::kBlockFrames] = {};
  int16_t loud[sistra::kBlockFrames];
  for (int16_t& v : loud) v = 10000;
  c->arm(sistra::RecordSource::Mic, 0.1f);
  c->process(quiet, quiet);
  CHECK(c->state() == sistra::Capture::State::Armed);
  CHECK_EQ(c->frames(), 0);
  c->process(loud, quiet);
  CHECK(c->state() == sistra::Capture::State::Recording);
  CHECK_EQ(c->frames(), sistra::kBlockFrames);
  int16_t buf[sistra::Capture::kRing];
  CHECK_EQ(c->read(buf, 1000), sistra::kBlockFrames);
  CHECK_EQ(buf[0], 10000);
  // The output instead: what the mic says doesn't matter.
  c->stop();
  c->finish();
  c->arm(sistra::RecordSource::Output, 0.0f);
  c->process(loud, quiet);
  CHECK_EQ(c->read(buf, 1000), sistra::kBlockFrames);
  CHECK_EQ(buf[5], 0);
  // A minute and it stops by itself.
  for (uint32_t f = 0; f < sistra::Capture::kMaxFrames; f += sistra::kBlockFrames) {
    c->process(loud, loud);
    c->read(buf, sistra::Capture::kRing);
  }
  CHECK(c->state() == sistra::Capture::State::Stopping);
  CHECK(!c->overflowed());
}

TEST(sistra_capture_says_when_it_overflowed) {
  auto c = std::make_unique<sistra::Capture>();
  int16_t loud[sistra::kBlockFrames];
  for (int16_t& v : loud) v = 100;
  c->arm(sistra::RecordSource::Mic, 0.0f);
  for (int b = 0; b < sistra::Capture::kRing / sistra::kBlockFrames + 4; ++b) c->process(loud, loud);
  CHECK(c->overflowed());
  CHECK(c->takePeak() > 0.0f);
  CHECK(c->takePeak() == 0.0f);
}

TEST(sistra_record_page_records_saves_and_assigns) {
  auto rig = demoRig();
  rig->studio.selectTrack(11);
  rig->keys("fn+5 enter");
  CHECK(rig->fake->recording);
  rig->fake->hum(500);  // a second
  rig->keys("enter");
  CHECK(rig->fake->capture.state() == sistra::Capture::State::Stopping);
  rig->fake->finishRecording();
  rig->tick();
  CHECK(std::strcmp(rig->record.lastFile(), "rec/rec-001.wav") == 0);
  CHECK(rig->fake->files.count("rec/rec-001.wav") == 1);
  rig->keys("senter");
  const sistra::Project& p = rig->fake->project();
  const uint8_t slot = p.tracks[11].sound.sample;
  CHECK(slot < sistra::kProjectSamples);
  CHECK(std::strcmp(p.samples[slot].path, "rec/rec-001.wav") == 0);
  CHECK(rig->studio.sampleOf(11).frames == 500 * sistra::kBlockFrames);
}

TEST(sistra_record_output_starts_the_pattern) {
  auto rig = demoRig();
  rig->keys("fn+5 = enter");
  CHECK(rig->fake->capture.source() == sistra::RecordSource::Output);
  CHECK(rig->fake->player().playing());
  rig->keys("enter");
  rig->fake->finishRecording();
  rig->tick();
  // Nothing went in, so nothing was saved.
  CHECK(rig->record.lastFile()[0] == '\0');
}

TEST(sistra_record_mic_gain_reaches_the_codec) {
  auto rig = demoRig();
  rig->keys("fn+5 down dec dec");
  CHECK_EQ(rig->fake->micGain, 18);
}

// ---- Trimming and cropping ----

TEST(sistra_sound_trim_keys_move_by_time_and_jump) {
  auto rig = demoRig();
  rig->keys("fn+3 down down down");  // Start, on track 1's kick
  const sistra::SampleRef kick = rig->studio.sampleOf(0);
  CHECK(kick.data != nullptr);
  rig->keys("=");
  // 5ms of the sample.
  const int fine = static_cast<int>(static_cast<uint64_t>(kick.rate) * 5 / 1000 * 65536 /
                                    kick.frames);
  CHECK(std::abs(rig->fake->project().tracks[0].sound.start - fine) <= 1);
  rig->keys("5");
  CHECK_EQ(rig->fake->project().tracks[0].sound.start, 5 * 65536 / 10);
  rig->keys("binc");  // Shift: 1/64
  CHECK_EQ(rig->fake->project().tracks[0].sound.start, 5 * 65536 / 10 + 1024);
  ui::RawKey fnInc;
  fnInc.key = '=';
  fnInc.fn = true;
  rig->app.handleKey(fnInc);  // Fn: 1/8
  CHECK_EQ(rig->fake->project().tracks[0].sound.start, 5 * 65536 / 10 + 1024 + 8192);
  // End can't go before Start.
  rig->keys("down 0");
  CHECK(rig->fake->project().tracks[0].sound.end > rig->fake->project().tracks[0].sound.start);
}

TEST(sistra_crop_names) {
  std::map<std::string, bool> taken;
  auto exists = [](const char* p, void* m) {
    return static_cast<std::map<std::string, bool>*>(m)->count(p) > 0;
  };
  char out[sistra::kPathLength];
  CHECK(sistra::cropPath("drums/kick deep.wav", out, sizeof(out), exists, &taken));
  CHECK(std::strcmp(out, "drums/kick deep crop.wav") == 0);
  taken["drums/kick deep crop.wav"] = true;
  CHECK(sistra::cropPath("drums/kick deep.wav", out, sizeof(out), exists, &taken));
  CHECK(std::strcmp(out, "drums/kick deep crop 2.wav") == 0);
  // A copy of a copy is named from the original.
  CHECK(sistra::cropPath("drums/kick deep crop.wav", out, sizeof(out), exists, &taken));
  CHECK(std::strcmp(out, "drums/kick deep crop 2.wav") == 0);
  // Too long for a project.
  std::string longName(60, 'x');
  CHECK(!sistra::cropPath((longName + ".wav").c_str(), out, sizeof(out), exists, &taken));
}

TEST(sistra_crop_makes_a_new_sample_and_puts_it_on_the_track) {
  auto rig = demoRig();
  const sistra::SampleRef before = rig->studio.sampleOf(0);
  rig->keys("fn+3 down down down 2 down 6 down enter");  // Start 20%, End 60%, Crop
  CHECK(rig->app.stackDepth() > 0);  // the confirm
  rig->keys("right enter");          // Yes
  CHECK_EQ(rig->fake->crops, 1);
  rig->tick();
  const sistra::Project& p = rig->fake->project();
  const sistra::Sound& s = p.tracks[0].sound;
  CHECK(std::strcmp(p.samples[s.sample].path, "drums/kick deep crop.wav") == 0);
  CHECK_EQ(s.start, 0);
  CHECK_EQ(s.end, 65535);
  CHECK(rig->fake->files.count("drums/kick deep crop.wav") == 1);
  const sistra::SampleRef after = rig->studio.sampleOf(0);
  CHECK(after.data != nullptr);
  const uint32_t want = static_cast<uint32_t>(static_cast<uint64_t>(before.frames) * 6 / 10) -
                        static_cast<uint32_t>(static_cast<uint64_t>(before.frames) * 2 / 10);
  CHECK(std::abs(static_cast<int>(after.frames) - static_cast<int>(want)) <= 2);
  // The same sound as the middle of the original.
  CHECK_EQ(after.data[100], before.data[before.frames * 2 / 10 + 100]);
  // The uncropped kick isn't the project's any more.
  for (const sistra::SampleSlot& slot : p.samples) {
    CHECK(std::strcmp(slot.path, "drums/kick deep.wav") != 0);
  }
}

TEST(sistra_crop_keeps_an_adpcm_sample_as_adpcm) {
  auto rig = demoRig();
  rig->keys("fn+2 ] ] ] ] ] ]");  // track 7, the glass
  CHECK_EQ(rig->studio.track(), 6);
  const sistra::SampleRef before = rig->studio.sampleOf(6);
  rig->keys("fn+3 down down down 2 down 6 down enter right enter");  // Start 20%, End 60%, Crop
  CHECK_EQ(rig->fake->crops, 1);
  rig->tick();
  const sistra::Project& p = rig->fake->project();
  const sistra::Sound& s = p.tracks[6].sound;
  CHECK(std::strcmp(p.samples[s.sample].path, "textures/bowed glass crop.wav") == 0);
  CHECK_EQ(p.samples[s.sample].rate, 32000 | sistra::kAdpcmBit);
  const sistra::SampleRef after = rig->studio.sampleOf(6);
  CHECK(after.blocks != nullptr);
  // The middle of the original, coded a second time: close, not exact.
  int16_t a[256];
  int16_t b[256];
  sistra::readFrames(after, 1000, 256, a);
  sistra::readFrames(before, before.frames * 2 / 10 + 1000, 256, b);
  double signal = 0.0, noise = 0.0;
  for (int i = 0; i < 256; ++i) {
    signal += static_cast<double>(b[i]) * b[i];
    noise += static_cast<double>(a[i] - b[i]) * (a[i] - b[i]);
  }
  CHECK(noise < signal / 30.0);
  // And its waveform draws, whole and zoomed.
  static ui::Canvas canvas;
  auto wavePixels = [&] {
    int lit = 0;
    for (int y = 0; y < ui::Canvas::kHeight; ++y) {
      for (int x = 0; x < ui::Canvas::kWidth; ++x) {
        const uint8_t c = canvas.at(x, y);
        lit += c == ui::kInfo || c == ui::kInfoDim;
      }
    }
    return lit;
  };
  rig->tick();
  rig->app.draw(canvas);
  std::printf("  wave pixels after crop: %d\n", wavePixels());
  CHECK(wavePixels() > 200);
  rig->keys("up up up");  // back to Start
  rig->app.draw(canvas);
  rig->keys("z z z");
  rig->app.draw(canvas);
  std::printf("  wave pixels zoomed: %d\n", wavePixels());
  CHECK(wavePixels() > 100);
}

TEST(sistra_crop_of_a_long_path_finds_its_crop) {
  // A path longer than a job's label: the crop has to be found by its whole path.
  auto rig = std::make_unique<sistra_render::Rig>();
  fillDemo(*rig->fake, rig->studio);
  const std::string path = "textures/field recordings/harbour at dawn.wav";
  rig->fake->addFile(path, rig->fake->files["drums/kick deep.wav"]);
  sistra::Project& p = rig->fake->project();
  p.tracks[0].sound.sample = static_cast<uint8_t>(p.slotFor(path.c_str(), 32000));
  p.dropUnusedSlots();
  rig->fake->clearJob();
  rig->tick();
  rig->fake->startLoadSlots(p.samples, sistra::kProjectSamples);
  rig->tick();
  CHECK(rig->studio.sampleOf(0).loaded());
  rig->keys("fn+3 down down down 2 down 6 down enter right enter");  // Start 20%, End 60%, Crop
  CHECK_EQ(rig->fake->crops, 1);
  rig->tick();
  const sistra::Sound& s = p.tracks[0].sound;
  CHECK(std::strcmp(p.samples[s.sample].path,
                    "textures/field recordings/harbour at dawn crop.wav") == 0);
  CHECK(rig->studio.sampleOf(0).loaded());
}

TEST(sistra_crop_needs_a_trim_first) {
  auto rig = demoRig();
  rig->keys("fn+3 down down down down down enter");  // Crop, with Start and End untouched
  CHECK_EQ(rig->fake->crops, 0);
  CHECK_EQ(rig->app.stackDepth(), 0);
}

TEST(sistra_sound_zooms_only_when_asked) {
  auto rig = demoRig();
  rig->keys("fn+3 down down down");  // Start
  CHECK_EQ(rig->sound.zoom(), 0);
  rig->keys("z z");
  CHECK_EQ(rig->sound.zoom(), 2);
  rig->keys("down");  // End keeps it
  CHECK_EQ(rig->sound.zoom(), 2);
  rig->keys("z z");
  CHECK_EQ(rig->sound.zoom(), 0);  // round to the whole sample
  static ui::Canvas canvas;
  rig->keys("z z z");  // x64 on a short kick still draws
  rig->app.draw(canvas);
}

TEST(sistra_sound_sets_up_modulation) {
  auto rig = demoRig();
  std::string downs;
  for (int i = 0; i < 23; ++i) downs += "down ";
  rig->keys(("fn+3 " + downs).c_str());  // LFO to
  rig->keys("= =");  // Off -> Pitch -> Cutoff
  const sistra::Sound& s = rig->fake->project().tracks[0].sound;
  CHECK(s.lfoTarget == sistra::ModTarget::Cutoff);
  rig->keys("down down binc");  // rate: 1 bar, four on to 8 bars
  CHECK_EQ(s.lfoRate, 8);
  rig->keys("down = down binc binc dec");  // restart Each hit, depth +19
  CHECK(s.lfoTrigger == sistra::LfoTrigger::Hit);
  CHECK_EQ(s.lfoDepth, 19);
  rig->keys("down bdec");  // filter env -10
  CHECK_EQ(s.fenvAmount, -10);
  rig->keys("down down down =");  // tilt X to Pitch
  CHECK(s.tiltXTarget == sistra::ModTarget::Pitch);
  rig->keys("down dec");
  CHECK_EQ(s.tiltXDepth, -1);
}

TEST(sistra_project_sets_the_shake_track) {
  auto rig = demoRig();
  std::string downs;
  for (int i = 0; i < 12; ++i) downs += "down ";
  rig->keys(("fn+7 " + downs).c_str());  // from Tempo to Shake plays
  rig->keys("= = =");
  CHECK_EQ(rig->fake->project().mix.shakeTrack, 3);
  rig->keys("down = =");
  CHECK_EQ(rig->fake->project().mix.shakeRepeats, 6);
  rig->keys("up dec dec dec dec");  // round past nothing to 16
  CHECK_EQ(rig->fake->project().mix.shakeTrack, 16);
}

TEST(sistra_steps_lock_modulation_depth) {
  auto rig = demoRig();
  rig->keys("fn+2 right enter");  // track 1, step 2
  // The lock cycle reaches the new settings: `l` starts on Cutoff, and seven more presses
  // go on to LFO depth.
  rig->keys("l l l l l l l l =");
  CHECK_EQ(rig->fake->project().locks.get(0, 0, 1, sistra::Param::LfoDepth), 101);
}

TEST(sistra_mixer_sets_drive_and_grit) {
  auto rig = demoRig();
  std::string downs;
  for (int i = 0; i < 10; ++i) downs += "down ";
  rig->keys(("fn+6 " + downs + "= =").c_str());  // Drive, two steps of 4
  CHECK_EQ(rig->fake->project().mix.drive, 8);
  rig->keys("down binc");  // Grit, a big step
  CHECK_EQ(rig->fake->project().mix.grit, 16);
}
