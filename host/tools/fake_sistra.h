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

  bool startImport(const char* path, uint32_t size, uint32_t time, uint16_t rate,
                   const uint32_t* keep = nullptr, int keepCount = 0) override {
    (void)keep;
    (void)keepCount;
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
  bool startLoadSlots(const sistra::SampleSlot* slots, int count) override {
    if (job_.state == sistra::JobState::Running) return false;
    ++slotLoads;
    for (int i = 0; i < count; ++i) {
      if (!slots[i].used()) continue;
      auto it = files.find(slots[i].path);
      if (it == files.end()) continue;
      if (pool_.findPath(sistra::hashText(slots[i].path), slots[i].rate) >= 0) continue;
      MemorySource src(it->second);
      sistra::PoolEntry entry;
      entry.pathHash = sistra::hashText(slots[i].path);
      entry.fileSize = static_cast<uint32_t>(it->second.size());
      entry.fileTime = times[slots[i].path];
      std::snprintf(entry.name, sizeof(entry.name), "%s", slots[i].path);
      static sistra::Importer importer;
      importer.run(src, pool_, entry, slots[i].rate, nullptr, nullptr);
    }
    pool_.commit();
    job_ = sistra::JobStatus{};
    job_.state = holdJobs ? sistra::JobState::Running : sistra::JobState::Done;
    job_.progress = holdJobs ? 0.3f : 1.0f;
    return true;
  }
  bool startCrop(const char* path, uint16_t rate, uint32_t from, uint32_t to,
                 const uint32_t* keep, int keepCount) override {
    (void)keep;
    (void)keepCount;
    if (job_.state == sistra::JobState::Running) return false;
    ++crops;
    job_ = sistra::JobStatus{};
    job_.state = sistra::JobState::Done;
    const int index = pool_.findPath(sistra::hashText(path), rate);
    char name[sistra::kPathLength];
    auto exists = [](const char* p, void* self) {
      return static_cast<FakeSistra*>(self)->files.count(p) > 0;
    };
    if (index < 0 || to > pool_.entry(index).frames ||
        !sistra::cropPath(path, name, sizeof(name), exists, this)) {
      job_.result = sistra::ImportResult::BadFile;
      return true;
    }
    const uint32_t frames = to - from;
    std::vector<uint8_t> w(sistra::kWavHeaderBytes + frames * 2);
    sistra::writeWavHeader(w.data(), sistra::poolHz(rate), frames);
    std::vector<int16_t> cut(frames);
    sistra::readFrames(sistra::sampleRef(pool_, index), from, frames, cut.data());
    std::memcpy(w.data() + sistra::kWavHeaderBytes, cut.data(), frames * 2);
    addFile(name, w);
    MemorySource src(w);
    sistra::PoolEntry entry;
    entry.pathHash = sistra::hashText(name);
    entry.fileSize = static_cast<uint32_t>(w.size());
    entry.fileTime = times[name];
    std::snprintf(entry.name, sizeof(entry.name), "%s", name);
    static sistra::Importer importer;
    job_.result = importer.run(src, pool_, entry, rate, nullptr, nullptr, nullptr, nullptr,
                               &job_.poolIndex);
    pool_.commit();
    std::snprintf(job_.label, sizeof(job_.label), "%s", name);
    std::snprintf(job_.path, sizeof(job_.path), "%s", name);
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
  void setSample(int slot, const sistra::SampleRef& sample) override {
    player_.setSample(slot, sample);
  }
  uint64_t nowMicros() const override { return micros; }

  int listProjects(sistra::FileInfo* out, int max) override {
    if (!sd) return -1;
    int n = 0;
    for (const auto& p : projects) {
      if (p.first.empty() || n >= max) continue;
      out[n] = sistra::FileInfo{};
      std::snprintf(out[n].name, sizeof(out[n].name), "%s", p.first.c_str());
      out[n].size = static_cast<uint32_t>(p.second.size());
      ++n;
    }
    return n;
  }
  int readProject(const char* name, uint8_t* out, int capacity) override {
    auto it = projects.find(name);
    if (!sd || it == projects.end()) return -1;
    const int size = static_cast<int>(it->second.size());
    if (!out) return size;
    if (capacity < size) return -1;
    std::memcpy(out, it->second.data(), it->second.size());
    return size;
  }
  bool writeProject(const char* name, const uint8_t* data, int size) override {
    if (!sd) return false;
    ++writes;
    projects[name] = std::vector<uint8_t>(data, data + size);
    return true;
  }

  bool hasMic() const override { return mic; }
  bool startRecording(sistra::RecordSource source, float threshold) override {
    if (job_.state == sistra::JobState::Running) return false;
    capture.arm(source, threshold);
    job_ = sistra::JobStatus{};
    job_.state = sistra::JobState::Running;
    std::snprintf(job_.label, sizeof(job_.label), "Recording");
    recording = true;
    return true;
  }
  void stopRecording() override { capture.stop(); }
  sistra::Capture::State recordState() const override { return capture.state(); }
  uint32_t recordedFrames() const override { return capture.frames(); }
  void listen(sistra::RecordSource source) override { capture.listen(source); }
  float takeInputPeak() override { return capture.takePeak(); }
  void setMicGain(uint8_t db) override { micGain = db; }
  // Plays the worker's part: everything captured goes into a new WAV on the card.
  void drain() {
    int16_t buf[512];
    for (;;) {
      const int n = capture.read(buf, 512);
      if (n == 0) break;
      captured.insert(captured.end(), buf, buf + n);
    }
  }
  void finishRecording() {
    drain();
    std::vector<int16_t> frames;
    frames.swap(captured);
    capture.finish();
    recording = false;
    job_ = sistra::JobStatus{};
    job_.state = sistra::JobState::Done;
    job_.done = static_cast<int>(frames.size());
    if (frames.empty()) return;
    char path[32];
    std::snprintf(path, sizeof(path), "rec/rec-%03d.wav", ++recordings);
    std::vector<uint8_t> w(sistra::kWavHeaderBytes + frames.size() * 2);
    sistra::writeWavHeader(w.data(), sistra::kSampleRate, static_cast<uint32_t>(frames.size()));
    std::memcpy(w.data() + sistra::kWavHeaderBytes, frames.data(), frames.size() * 2);
    addFile(path, w);
    std::snprintf(job_.label, sizeof(job_.label), "%s", path);
    std::snprintf(job_.path, sizeof(job_.path), "%s", path);
  }
  // Feeds the capture `blocks` blocks of a tone, as the mic would.
  void hum(int blocks, int16_t level = 8000) {
    int16_t mic[sistra::kBlockFrames];
    int16_t out[sistra::kBlockFrames] = {};
    for (int b = 0; b < blocks; ++b) {
      for (int i = 0; i < sistra::kBlockFrames; ++i) mic[i] = (i & 8) ? level : -level;
      capture.process(mic, out);
      drain();
    }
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
  int slotLoads = 0;
  int crops = 0;
  int writes = 0;
  bool mic = true;
  bool recording = false;
  int recordings = 0;
  uint8_t micGain = 0;
  sistra::Capture capture;
  std::vector<int16_t> captured;
  uint64_t micros = 1000000;
  // Saved projects by name; "" is the working copy.
  std::map<std::string, std::vector<uint8_t>> projects;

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
