#pragma once
#include <cstdint>
#include <cstdio>
#include <vector>

#include "cards/model.h"

// Stands in for the Workshop Cardputer's board in the desktop renderer and the UI tests.
// A started write stays "running" until the test calls finish().
class FakeCards : public cards::Model {
 public:
  cards::LinkStatus link() const override { return linkStatus; }
  bool sdCard() const override { return sd; }
  int localCount() const override { return static_cast<int>(files.size()); }
  bool localFile(int index, cards::LocalFile& out) const override {
    if (index < 0 || index >= localCount()) return false;
    out = files[static_cast<size_t>(index)];
    return true;
  }
  void scanLocal() override { ++scans; }

  bool startWrite(const cards::WriteSource& source) override {
    if (jobStatus.running || source.index < 0 || source.index >= localCount()) return false;
    lastSource = source;
    ++writesStarted;
    jobStatus = cards::JobStatus{};
    jobStatus.kind = cards::JobKind::Write;
    jobStatus.running = true;
    jobStatus.phase = cards::WritePhase::Checking;
    std::snprintf(jobStatus.name, sizeof(jobStatus.name), "%s",
                  files[static_cast<size_t>(source.index)].name);
    return true;
  }
  cards::JobStatus job() const override { return jobStatus; }

  bool restartComputer() override {
    ++restarts;
    return linkStatus.link == cards::Link::BootRom && !jobStatus.running;
  }

  // Test helpers.
  void setLink(cards::Link link, uint16_t vid = 0, uint16_t pid = 0) {
    linkStatus.link = link;
    linkStatus.vid = vid;
    linkStatus.pid = pid;
  }
  void addFile(const char* name, uint32_t bytes) {
    cards::LocalFile f;
    std::snprintf(f.name, sizeof(f.name), "%s", name);
    f.bytes = bytes;
    files.push_back(f);
  }
  void progress(cards::WritePhase phase, uint32_t done, uint32_t total) {
    jobStatus.phase = phase;
    jobStatus.done = done;
    jobStatus.total = total;
  }
  void finish(const cards::WriteResult& result) {
    jobStatus.running = false;
    jobStatus.result = result;
    jobStatus.phase = result.ok() ? cards::WritePhase::Done : cards::WritePhase::Failed;
  }

  cards::LinkStatus linkStatus;
  bool sd = true;
  std::vector<cards::LocalFile> files;
  cards::JobStatus jobStatus;
  cards::WriteSource lastSource;
  int writesStarted = 0;
  int restarts = 0;
  int scans = 0;
};
