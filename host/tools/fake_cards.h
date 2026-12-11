#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "cards/catalog.h"
#include "cards/model.h"
#include "cards/panel.h"
#include "cards/readme_text.h"
#include "cards/net_model.h"
#include "cards/scores.h"
#include "ui/keys.h"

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

  bool cardPanel(const cards::CardDetail& card, cards::CardPanel& out) override {
    ++panelReads;
    auto it = panels.find(card.id);
    if (panelFails || it == panels.end() || !card.hasPanel()) return false;
    return out.parse(it->second.data(), static_cast<uint32_t>(it->second.size()), card.id);
  }
  bool readmeText(const cards::CardDetail& card, char* out, int size) override {
    if (size > 0) out[0] = '\0';
    auto it = readmes.find(card.id);
    if (it == readmes.end()) return false;
    cards::readmeToText(it->second.c_str(), out, size);
    return true;
  }

  uint8_t cardScore(int index) const override {
    if (index < 0 || index >= static_cast<int>(cardList.size())) return 0;
    return cardList[static_cast<size_t>(index)].stars;
  }
  bool setCardScore(int index, const cards::CardDetail& card, uint8_t stars) override {
    if (!sd || scoreFails || catalogStatus.state != cards::CatalogState::Ready || index < 0 ||
        index >= static_cast<int>(cardList.size()) ||
        std::strcmp(cardList[static_cast<size_t>(index)].detail.id, card.id) != 0) {
      return false;
    }
    if (stars > cards::kMaxStars) stars = cards::kMaxStars;
    cardList[static_cast<size_t>(index)].stars = stars;
    ++scoreCount;
    return true;
  }
  uint32_t scoreChanges() const override { return scoreCount; }

  int noteText(const cards::CardDetail& card, char* out, int size, bool& cut) override {
    cut = false;
    if (size > 0) out[0] = '\0';
    if (!sd || noteReadFails) return -1;
    auto it = notes.find(card.id);
    if (it == notes.end()) return 0;
    return cards::foldPlainText(it->second.data(), static_cast<int>(it->second.size()), out,
                                size, cut);
  }
  bool saveNote(const cards::CardDetail& card, const char* text) override {
    if (!sd || noteWriteFails) return false;
    ++noteSaves;
    if (!text || !text[0]) {
      notes.erase(card.id);
    } else {
      notes[card.id] = text;
    }
    return true;
  }
  uint32_t noteBytes(const cards::CardDetail& card) const override {
    auto it = notes.find(card.id);
    return sd && it != notes.end() ? static_cast<uint32_t>(it->second.size()) : 0;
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

  bool startIdentify() override {
    if (linkStatus.link != cards::Link::BootRom || jobStatus.running) return false;
    ++identifies;
    slotInfo.state = cards::SlotState::Reading;
    return true;
  }
  cards::SlotInfo slot() const override { return slotInfo; }

  // Test helpers.
  void setSlot(cards::SlotState state, const char* title = "", const char* firmware = "",
               int sharing = 0) {
    slotInfo.state = state;
    std::snprintf(slotInfo.title, sizeof(slotInfo.title), "%s", title);
    std::snprintf(slotInfo.firmware, sizeof(slotInfo.firmware), "%s", firmware);
    slotInfo.cards = sharing;
  }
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
  // Gives a card a panel: its block in panels.txt's lines, without the N line.
  void setPanel(int index, const std::string& lines) {
    cards::CardDetail& d = cardList[static_cast<size_t>(index)].detail;
    const std::string block = lines + "N\t" + d.id + "\n";
    panels[d.id] = block;
    d.panelOffset = 0;
    d.panelLength = static_cast<uint32_t>(block.size());
    d.readmeUrl[0] = '\0';
  }
  // Gives a card a README instead: its address, and what's on the SD card if `onSd`.
  void setReadme(int index, const char* markdown, bool onSd = true) {
    cards::CardDetail& d = cardList[static_cast<size_t>(index)].detail;
    d.panelLength = 0;
    std::snprintf(d.readmeUrl, sizeof(d.readmeUrl),
                  "https://raw.githubusercontent.com/o/r/main/releases/%s/README.md", d.id);
    if (onSd) {
      readmes[d.id] = markdown;
    } else {
      readmes.erase(d.id);
    }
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
    uint8_t stars = 0;
  };

  cards::LinkStatus linkStatus;
  cards::CatalogStatus catalogStatus;
  std::vector<FakeCard> cardList;
  bool detailFails = false;
  int detailReads = 0;
  std::map<std::string, std::string> panels;   // by card id: its block
  std::map<std::string, std::string> readmes;  // by card id: its README.md
  bool panelFails = false;
  int panelReads = 0;
  std::map<std::string, std::string> notes;  // by card id: notes/<id>.txt as it is on the SD card
  bool noteReadFails = false;
  bool noteWriteFails = false;
  int noteSaves = 0;
  bool scoreFails = false;    // setCardScore says the SD card can't be written
  uint32_t scoreCount = 0;    // what scoreChanges() says
  unsigned long long shaCounter = 0;
  bool sd = true;
  std::vector<cards::LocalFile> files;
  cards::JobStatus jobStatus;
  cards::WriteSource lastSource;
  int writesStarted = 0;
  int restarts = 0;
  cards::SlotInfo slotInfo;
  int identifies = 0;
  int scans = 0;
};

// The keys that type `text` on the Cardputer: a symbol or capital is its unshifted key with
// Shift held.
inline std::vector<ui::RawKey> typedKeys(const char* text) {
  static const char kShifted[] = "!@#$%^&*()_+{}|:\"<>?";
  static const char kBase[] = "1234567890-=[]\\;',./";
  std::vector<ui::RawKey> keys;
  for (const char* p = text; *p; ++p) {
    ui::RawKey k;
    k.key = *p;
    if (*p >= 'A' && *p <= 'Z') {
      k.key = static_cast<char>(*p - 'A' + 'a');
      k.shift = true;
    } else if (const char* at = *p ? std::strchr(kShifted, *p) : nullptr) {
      k.key = kBase[at - kShifted];
      k.shift = true;
    }
    keys.push_back(k);
    k.pressed = false;
    keys.push_back(k);
  }
  return keys;
}

// Stands in for WiFi. A started job stays "running" until the test calls finish().
class FakeNet : public cards::NetModel {
 public:
  cards::NetStatus net() const override { return status; }
  cards::NetJob netJob() const override { return jobStatus; }

  bool startScan() override {
    if (busy) return false;
    ++scans;
    begin(cards::NetJobKind::Scan, "");
    if (instantScan) finish(scanError);
    return true;
  }
  int networkCount() const override { return static_cast<int>(networks.size()); }
  bool network(int index, cards::Network& out) const override {
    if (index < 0 || index >= networkCount()) return false;
    out = networks[static_cast<size_t>(index)];
    return true;
  }
  bool startJoin(const char* ssid, const char* password) override {
    if (busy) return false;
    ++joins;
    lastSsid = ssid ? ssid : "<null>";
    lastPassword = password ? password : "<null>";
    begin(cards::NetJobKind::Join, ssid);
    return true;
  }
  void wifiOff() override {
    ++offs;
    status.state = cards::NetState::Off;
  }
  bool startUpdate() override {
    if (busy) return false;
    ++updates;
    begin(cards::NetJobKind::Update, "");
    return true;
  }
  bool startDownload(const cards::WriteSource& source) override {
    if (busy) return false;
    ++downloads;
    lastSource = source;
    begin(cards::NetJobKind::Download, downloadName.c_str());
    return true;
  }
  bool startReadme(int cardIndex) override {
    if (busy) return false;
    ++readmes;
    lastReadme = cardIndex;
    begin(cards::NetJobKind::Readme, downloadName.c_str());
    return true;
  }
  uint32_t firmwareChanges() const override { return changes; }

  // Test helpers.
  void progress(uint32_t done, uint32_t total) {
    jobStatus.done = done;
    jobStatus.total = total;
  }
  void finish(cards::NetError error = cards::NetError::None, int httpStatus = 0,
              bool unchanged = false) {
    jobStatus.running = false;
    jobStatus.error = error;
    jobStatus.httpStatus = httpStatus;
    jobStatus.unchanged = unchanged;
  }
  void addNetwork(const char* ssid, int rssi, bool open = false) {
    cards::Network n;
    std::snprintf(n.ssid, sizeof(n.ssid), "%s", ssid);
    n.rssi = static_cast<int8_t>(rssi);
    n.open = open;
    networks.push_back(n);
  }
  void setSaved(const char* ssid) { std::snprintf(status.saved, sizeof(status.saved), "%s", ssid); }
  // The radio on with no network joined, as after a scan.
  void setOn() { status.state = cards::NetState::On; }
  void setJoined(const char* ssid, int rssi) {
    status.state = cards::NetState::Joined;
    status.rssi = rssi;
    std::snprintf(status.ssid, sizeof(status.ssid), "%s", ssid);
  }

  cards::NetStatus status;
  cards::NetJob jobStatus;
  std::vector<cards::Network> networks;
  int scans = 0;
  int joins = 0;
  int updates = 0;
  int downloads = 0;
  int readmes = 0;
  int lastReadme = -1;
  int offs = 0;
  std::string lastSsid;
  std::string lastPassword;
  cards::WriteSource lastSource;
  std::string downloadName = "Firmware";  // what a started download is called
  uint32_t changes = 0;
  bool busy = false;  // every start...() says no
  // A scan is over as soon as it starts, with this result, so a test needn't call finish().
  bool instantScan = false;
  cards::NetError scanError = cards::NetError::None;

 private:
  void begin(cards::NetJobKind kind, const char* name) {
    jobStatus = cards::NetJob{};
    jobStatus.kind = kind;
    jobStatus.running = true;
    std::snprintf(jobStatus.name, sizeof(jobStatus.name), "%s", name ? name : "");
  }
};
