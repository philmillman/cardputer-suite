#pragma once
#include <cstdint>
#include <optional>

#include "cards/card_writer.h"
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
  bool startWrite(const cards::WriteSource& source) override;
  cards::JobStatus job() const override;
  bool restartComputer() override;

 private:
  enum class Request : uint8_t { None, Write, Restart };

  static void taskEntry(void* self);
  void run();
  void write();
  void onWriteProgress(cards::WritePhase phase, uint32_t done, uint32_t total) override;

  TaskHandle_t task_ = nullptr;
  SemaphoreHandle_t lock_ = nullptr;  // guards status_ and request_
  cards::JobStatus status_;
  Request request_ = Request::None;
  char path_[96] = "";

  // Only the UI task touches the list; a job is handed the path it needs.
  cards::LocalFiles files_;

  // Only the worker task touches these. The writer holds two 4KB sectors, so it lives
  // here and not on the task's stack.
  UsbTransport transport_;
  cards::FileReader file_;
  std::optional<cards::CardWriter> writer_;
};

}  // namespace wscards
