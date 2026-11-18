#pragma once
// Stands in for Sistra Cardputer's board in the desktop renderer and tests: an SD card in
// memory, a pool in RAM, and loads that finish at once (or are held, to draw one going).
#include <cstdio>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fake_pool.h"
#include "sistra/backend.h"
#include "sistra/engine.h"
#include "sistra/import.h"
#include "sistra/player.h"
#include "sistra/project.h"

class FakeSistra : public sistra::Backend {
 public:
  FakeSistra()
      : flash(8 * 1024 * 1024),
        pool_(flash),
        project_(new sistra::Project),
        engine_(new sistra::Engine),
        player_(*project_, *engine_) {
    pool_.mount();
    engine_->prepare();
  }

  // A file under /samples, with its folders made as needed.
  void addFile(const std::string& path, std::vector<uint8_t> bytes, uint32_t time = 1000) {
    files[path] = bytes;
    times[path] = time;
    std::string folder = path;
    for (;;) {
      const size_t slash = folder.rfind('/');
      if (slash == std::string::npos) break;
      folder = folder.substr(0, slash);
      folders[folder] = true;
    }
  }

  bool sdReady() const override { return sd; }

  int listFolder(const char* path, sistra::FileInfo* out, int max) override {
    ++listings;
    const std::string dir = path;
    if (!dir.empty() && !folders.count(dir)) return -1;
    if (!samplesFolder) return -1;
    int n = 0;
    std::map<std::string, bool> seen;
    auto childOf = [&](const std::string& p, std::string& child, bool& isFolder) {
      const std::string prefix = dir.empty() ? "" : dir + "/";
      if (p.compare(0, prefix.size(), prefix) != 0) return false;
      const std::string rest = p.substr(prefix.size());
      if (rest.empty()) return false;
      const size_t slash = rest.find('/');
      isFolder = slash != std::string::npos;
      child = isFolder ? rest.substr(0, slash) : rest;
      return true;
    };
    for (const auto& f : files) {
      std::string child;
      bool isFolder = false;
      if (!childOf(f.first, child, isFolder) || seen.count(child) || n >= max) continue;
      seen[child] = true;
      sistra::FileInfo& info = out[n++];
      info = sistra::FileInfo{};
      std::snprintf(info.name, sizeof(info.name), "%s", child.c_str());
      info.folder = isFolder;
      if (!isFolder) {
        info.size = static_cast<uint32_t>(f.second.size());
        info.time = times[f.first];
      }
    }
    return n;
  }

  const sistra::Pool& pool() const override { return pool_; }
  sistra::Pool& writablePool() { return pool_; }

  bool startImport(const char* path, uint32_t size, uint32_t time, uint16_t rate) override {
    if (job_.state == sistra::JobState::Running) return false;
    ++imports;
    lastImport = path;
    job_ = sistra::JobStatus{};
    job_.state = sistra::JobState::Running;
    job_.total = 1;
    std::snprintf(job_.label, sizeof(job_.label), "%s", path);
    if (holdJobs) {
      job_.progress = 0.4f;
      return true;
    }
    auto it = files.find(path);
    job_.state = sistra::JobState::Done;
    job_.done = 1;
    job_.progress = 1.0f;
    if (it == files.end()) {
      job_.result = sistra::ImportResult::BadFile;
      return true;
    }
    MemorySource src(it->second);
    sistra::PoolEntry entry;
    entry.pathHash = sistra::hashText(path);
    entry.fileSize = size;
    entry.fileTime = time;
    const char* leaf = std::strrchr(path, '/');
    std::snprintf(entry.name, sizeof(entry.name), "%s", leaf ? leaf + 1 : path);
    static sistra::Importer importer;
    job_.result = importer.run(src, pool_, entry, rate, nullptr, nullptr, nullptr, nullptr,
                               &job_.poolIndex);
    pool_.commit();
    return true;
  }
  sistra::JobStatus job() const override { return job_; }
  void clearJob() override {
    if (job_.state == sistra::JobState::Done) job_ = sistra::JobStatus{};
  }

  sistra::Project& project() override { return *project_; }
  void lock() override { ++lockDepth; }
  void unlock() override { --lockDepth; }
  const sistra::Player& player() const override { return player_; }
  sistra::Player& writablePlayer() { return player_; }
  sistra::Engine& engine() { return *engine_; }
  void send(const sistra::PlayerCommand& c) override {
    commands.push_back(c);
    if (c.type == sistra::PlayerCommand::Preview) {
      ++previews;
      lastPreview = c.sample;
    } else if (c.type == sistra::PlayerCommand::StopPreview) {
      ++stops;
    }
    player_.command(c);
  }
  // Runs the audio side for `blocks` blocks, as the board's audio task would.
  void run(int blocks) {
    float out[sistra::kBlockFrames];
    for (int i = 0; i < blocks; ++i) {
      player_.process();
      engine_->render(out);
    }
  }

  RamPoolStorage flash;
  std::map<std::string, std::vector<uint8_t>> files;
  std::map<std::string, uint32_t> times;
  std::map<std::string, bool> folders;
  bool sd = true;
  bool samplesFolder = true;
  bool holdJobs = false;
  int listings = 0;
  int imports = 0;
  std::string lastImport;
  int previews = 0;
  int stops = 0;
  sistra::SampleRef lastPreview;
  std::vector<sistra::PlayerCommand> commands;
  int lockDepth = 0;

 private:
  sistra::Pool pool_;
  sistra::JobStatus job_;
  std::unique_ptr<sistra::Project> project_;
  std::unique_ptr<sistra::Engine> engine_;
  sistra::Player player_;
};

// A short mono WAV, 16-bit at `rate`, of a decaying tone.
inline std::vector<uint8_t> toneWav(uint32_t rate, uint32_t frames, float hz = 220.0f) {
  std::vector<uint8_t> w(44 + frames * 2);
  sistra::writeWavHeader(w.data(), rate, frames);
  for (uint32_t i = 0; i < frames; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(rate);
    const float v = std::sin(6.2831853f * hz * t) * std::exp(-t * 3.0f) * 0.7f;
    const int16_t s = static_cast<int16_t>(v * 32767.0f);
    w[44 + i * 2] = static_cast<uint8_t>(s);
    w[45 + i * 2] = static_cast<uint8_t>(s >> 8);
  }
  return w;
}

// The card used by the renders and tests: a few folders of drums and sounds.
inline void fillCard(FakeSistra& fake) {
  fake.addFile("drums/kick deep.wav", toneWav(44100, 20000, 55.0f));
  fake.addFile("drums/kick short.wav", toneWav(44100, 8000, 70.0f));
  fake.addFile("drums/snare brush.wav", toneWav(48000, 12000, 190.0f));
  fake.addFile("drums/hat closed.wav", toneWav(44100, 3000, 3000.0f));
  fake.addFile("drums/hat open.wav", toneWav(44100, 22000, 2800.0f));
  fake.addFile("drums/rim.wav", toneWav(44100, 2500, 900.0f));
  fake.addFile("textures/harbour rain.wav", toneWav(32000, 32000 * 4, 300.0f));
  fake.addFile("textures/bowed glass.wav", toneWav(48000, 48000 * 3, 660.0f));
  fake.addFile("textures/tape hiss.wav", toneWav(22050, 22050 * 2, 5000.0f));
  fake.addFile("voice memo 14.wav", toneWav(32000, 32000 * 6, 180.0f));
  fake.addFile("field stem.wav", toneWav(44100, 44100 * 8, 110.0f));
  fake.addFile("notes.txt", std::vector<uint8_t>(10, 'x'));
}
