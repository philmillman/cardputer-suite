#pragma once
#include <cstdint>
#include <optional>

#include "cards/card_writer.h"
#include "cards/catalog.h"
#include "cards/io.h"
#include "cards/local_files.h"
#include "cards/model.h"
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
class Worker : public cards::Model, private cards::WriteObserver {
 public:
  esp_err_t begin();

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
  uint32_t firmwareBytes(const char* sha256) const override;
  bool startWrite(const cards::WriteSource& source) override;
  cards::JobStatus job() const override;
  bool restartComputer() override;

 private:
  enum class Request : uint8_t { None, Write, Restart, Catalog };

  static void taskEntry(void* self);
  static void onCatalogProgress(uint32_t done, uint32_t total, void* self);
  void run();
  void write();
  void loadCatalog();
  void findFirmwareOnSd();
  void setCatalog(cards::CatalogState state, uint32_t done = 0, uint32_t total = 0);
  bool queue(Request request);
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

  // Only the worker task touches these. The writer holds two 4KB sectors, so it lives
  // here and not on the task's stack.
  UsbTransport transport_;
  cards::FileReader file_;
  std::optional<cards::CardWriter> writer_;
};

}  // namespace wscards
