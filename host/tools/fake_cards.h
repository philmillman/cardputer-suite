#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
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

  cards::CatalogStatus catalog() const override {
    cards::CatalogStatus s = catalogStatus;
    if (s.state == cards::CatalogState::Ready) s.cards = static_cast<int>(cardList.size());
    return s;
  }
  bool card(int index, cards::CardEntry& out) const override {
    if (catalogStatus.state != cards::CatalogState::Ready || index < 0 ||
        index >= static_cast<int>(cardList.size())) {
      return false;
    }
    out = cardList[static_cast<size_t>(index)].entry;
    return true;
  }
  uint8_t cardOnSd(int index) const override {
    if (index < 0 || index >= static_cast<int>(cardList.size())) return 0;
    return cardList[static_cast<size_t>(index)].onSd;
  }
  bool cardDetail(int index, cards::CardDetail& out) override {
    ++detailReads;
    if (detailFails || index < 0 || index >= static_cast<int>(cardList.size())) return false;
    out = cardList[static_cast<size_t>(index)].detail;
    return true;
  }
  uint32_t firmwareBytes(const char* sha256) const override {
    for (const FakeCard& c : cardList) {
      for (int i = 0; i < c.detail.firmwareCount; ++i) {
        if (std::strcmp(c.detail.firmwares[i].sha256, sha256) == 0 && ((c.onSd >> i) & 1)) {
          return c.bytes[i];
        }
      }
    }
    return 0;
  }

  bool startWrite(const cards::WriteSource& source) override {
    if (jobStatus.running || source.index < 0) return false;
    const char* name = "";
    if (source.kind == cards::WriteSource::Kind::CatalogCard) {
      if (source.index >= static_cast<int>(cardList.size())) return false;
      const FakeCard& c = cardList[static_cast<size_t>(source.index)];
      if (source.variant < 0 || source.variant >= c.detail.firmwareCount) return false;
      if (!((c.onSd >> source.variant) & 1)) return false;
      name = c.detail.title;
    } else {
      if (source.index >= localCount()) return false;
      name = files[static_cast<size_t>(source.index)].name;
    }
    lastSource = source;
    ++writesStarted;
    jobStatus = cards::JobStatus{};
    jobStatus.kind = cards::JobKind::Write;
    jobStatus.running = true;
    jobStatus.phase = cards::WritePhase::Checking;
    std::snprintf(jobStatus.name, sizeof(jobStatus.name), "%s", name);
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

  // A firmware of an invented card, for addCard().
  struct Firmware {
    const char* name;
    uint32_t bytes;
    bool onSd;
    bool needs16mb;
  };
  // Adds a card to the catalogue, which becomes Ready. `status` is R, B, W or -.
  int addCard(const char* title, char status, const char* version, const char* creator,
              const char* shortDescription, const char* summary,
              const std::vector<Firmware>& firmwares, bool draft = false) {
    FakeCard c;
    cards::CardDetail& d = c.detail;
    std::snprintf(d.id, sizeof(d.id), "%02d", static_cast<int>(cardList.size()) + 1);
    std::snprintf(d.title, sizeof(d.title), "%s", title);
    std::snprintf(d.version, sizeof(d.version), "%s", version);
    std::snprintf(d.creator, sizeof(d.creator), "%s", creator);
    std::snprintf(d.license, sizeof(d.license), "MIT");
    std::snprintf(d.shortDescription, sizeof(d.shortDescription), "%s", shortDescription);
    std::snprintf(d.summary, sizeof(d.summary), "%s", summary);
    d.status = status;
    d.draft = draft;
    d.firmwareCount = static_cast<int>(firmwares.size());
    bool all16 = !firmwares.empty();
    for (size_t i = 0; i < firmwares.size() && i < cards::kMaxFirmwares; ++i) {
      cards::CardFirmware& f = d.firmwares[i];
      std::snprintf(f.name, sizeof(f.name), "%s", firmwares[i].name);
      ++shaCounter;
      std::snprintf(f.sha256, sizeof(f.sha256), "%016llx%016llx%016llx%016llx",
                    shaCounter * 0x9E3779B97F4A7C15ull, shaCounter, 0x1234ull, 0xabcdefull);
      f.needs16mb = firmwares[i].needs16mb;
      c.bytes[i] = firmwares[i].bytes;
      if (firmwares[i].onSd) c.onSd = static_cast<uint8_t>(c.onSd | (1u << i));
      all16 = all16 && firmwares[i].needs16mb;
    }
    d.needs16mb = all16;
    cards::CardEntry& e = c.entry;
    std::snprintf(e.title, sizeof(e.title), "%s", title);
    e.status = status;
    e.draft = draft;
    e.needs16mb = all16;
    e.firmwares = static_cast<uint8_t>(d.firmwareCount);
    cardList.push_back(c);
    catalogStatus.state = cards::CatalogState::Ready;
    return static_cast<int>(cardList.size()) - 1;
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

  struct FakeCard {
    cards::CardDetail detail;
    cards::CardEntry entry;
    uint8_t onSd = 0;                          // bit i: firmware i is on the SD card
    uint32_t bytes[cards::kMaxFirmwares] = {};  // each firmware's size when it is
  };

  cards::LinkStatus linkStatus;
  cards::CatalogStatus catalogStatus;
  std::vector<FakeCard> cardList;
  bool detailFails = false;
  int detailReads = 0;
  unsigned long long shaCounter = 0;
  bool sd = true;
  std::vector<cards::LocalFile> files;
  cards::JobStatus jobStatus;
  cards::WriteSource lastSource;
  int writesStarted = 0;
  int restarts = 0;
  int scans = 0;
};
