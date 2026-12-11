#pragma once
#include <cstdint>
#include <optional>

#include "cards/card_writer.h"
#include "cards/catalog.h"
#include "cards/io.h"
#include "cards/local_files.h"
#include "cards/model.h"
#include "cards/net_model.h"
#include "cards/picoboot.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace wscards {

// The Computer's boot ROM over the Cardputer's USB port.
class UsbTransport : public cards::Transport {
 public:
  bool control(uint8_t requestType, uint8_t request, uint8_t* data, int length,
               uint32_t timeoutMs) override;
  bool bulkOut(const uint8_t* data, int length, uint32_t timeoutMs) override;
  int bulkIn(uint8_t* out, int capacity, uint32_t timeoutMs) override;
};

// The board behind the screens. Writing a card takes from seconds to minutes and blocks
// on USB, so it runs on a task of its own; the UI starts a job and watches job().
class Worker : public cards::Model, public cards::NetModel, private cards::WriteObserver {
 public:
  esp_err_t begin();
  // The least stack the worker task has had spare, in bytes, for the System page.
  int stackFree() const;

  cards::LinkStatus link() const override;
  bool sdCard() const override;
  int localCount() const override { return files_.count(); }
  bool localFile(int index, cards::LocalFile& out) const override {
    return files_.file(index, out);
  }
  void scanLocal() override;
  cards::CatalogStatus catalog() const override;
  bool card(int index, cards::CardEntry& out) const override;
  uint8_t cardOnSd(int index) const override;
  bool cardDetail(int index, cards::CardDetail& out) override;
  bool cardPanel(const cards::CardDetail& card, cards::CardPanel& out) override;
  bool readmeText(const cards::CardDetail& card, char* out, int size) override;
  uint8_t cardScore(int index) const override;
  bool setCardScore(int index, const cards::CardDetail& card, uint8_t stars) override;
  uint32_t scoreChanges() const override;
  int noteText(const cards::CardDetail& card, char* out, int size, bool& cut) override;
  bool saveNote(const cards::CardDetail& card, const char* text) override;
  uint32_t noteBytes(const cards::CardDetail& card) const override;
  uint32_t firmwareBytes(const char* sha256) const override;
  bool startWrite(const cards::WriteSource& source) override;
  cards::JobStatus job() const override;
  bool restartComputer() override;
  bool startIdentify() override;
  cards::SlotInfo slot() const override;

  // WiFi, in cards_net.cpp.
  cards::NetStatus net() const override;
  cards::NetJob netJob() const override;
  bool startScan() override;
  int networkCount() const override;
  bool network(int index, cards::Network& out) const override;
  bool startJoin(const char* ssid, const char* password) override;
  void wifiOff() override;
  bool startUpdate() override;
  bool startDownload(const cards::WriteSource& source) override;
  bool startReadme(int cardIndex) override;
  uint32_t firmwareChanges() const override;

 private:
  enum class Request : uint8_t {
    None,
    Write,
    Restart,
    Catalog,
    Scan,
    Join,
    Update,
    Download,
    Readme,
    WifiOff,
    Identify,
  };

  static void taskEntry(void* self);
  static void onCatalogProgress(uint32_t done, uint32_t total, void* self);
  void run();
  void write();
  void loadCatalog();
  void findFirmwareOnSd();
  void identify();
  void setSlot(const cards::SlotInfo& info);
  void setCatalog(cards::CatalogState state, uint32_t done = 0, uint32_t total = 0);
  bool queue(Request request);

  // Network jobs, on the worker task.
  bool queueNet(Request request, cards::NetJobKind kind, const char* name);
  void finishNet(cards::NetError error, int httpStatus = 0, bool unchanged = false);
  void netProgress(uint32_t done, uint32_t total);
  bool startRadio(cards::NetError& error);
  bool join(const char* ssid, const char* password, bool remember, cards::NetError& error);
  bool joinRemembered(cards::NetError& error);
  void scan();
  void joinJob();
  void update();
  void download();
  void readme();
  void onWriteProgress(cards::WritePhase phase, uint32_t done, uint32_t total) override;

  TaskHandle_t task_ = nullptr;
  SemaphoreHandle_t lock_ = nullptr;  // guards status_ and request_
  cards::JobStatus status_;
  Request request_ = Request::None;
  char path_[112] = "";

  // Only the UI task touches the list; a job is handed the path it needs.
  cards::LocalFiles files_;

  // The catalogue. The index and the one card's worth of scratch are shared between the
  // worker, which opens it and looks through it, and the UI, which reads a card when it's
  // opened; catalogLock_ keeps them apart. The state is under lock_ with the job's.
  SemaphoreHandle_t catalogLock_ = nullptr;
  cards::CatalogIndex index_;
  cards::CardDetail detail_;
  cards::CatalogStatus catalog_;
  uint8_t onSd_[cards::CatalogIndex::kMaxCards] = {};
  // Each card's stars, from scores.txt. Read with the catalogue; after that only the UI
  // task changes them.
  uint8_t scores_[cards::CatalogIndex::kMaxCards] = {};
  uint32_t scoreChanges_ = 0;

  // What was last found in the Computer's slot. Under lock_.
  cards::SlotInfo slot_;

  // WiFi. All under lock_ apart from where it says.
  cards::NetJob net_;
  cards::Network networks_[cards::kMaxNetworks];
  int networkCount_ = 0;
  char savedSsid_[33] = "";
  char joiningSsid_[33] = "";  // while a join is going on, whichever job asked for it
  // What the job that's queued was asked for.
  char joinSsid_[33] = "";
  char joinPassword_[cards::kMaxPassword + 1] = "";
  bool joinUseSaved_ = false;
  cards::WriteSource downloadSource_;
  int readmeCard_ = -1;
  uint32_t firmwareChanges_ = 0;
  // Signal strength is asked for every couple of seconds at most; only the UI task does.
  mutable int rssi_ = 0;
  mutable uint32_t rssiAtMs_ = 0;

  // Only the worker task touches these. The writer holds two 4KB sectors, so it lives
  // here and not on the task's stack.
  UsbTransport transport_;
  cards::FileReader file_;
  std::optional<cards::CardWriter> writer_;
};

}  // namespace wscards
