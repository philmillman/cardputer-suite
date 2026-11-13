#include "cards_worker.h"

#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "platform/sd_card.h"
#include "platform/usb_picoboot.h"

namespace wscards {
namespace {

constexpr const char* kTag = "worker";
// uf2Check and the FAT driver under it each want a 512-byte block and more on the stack.
constexpr uint32_t kStackBytes = 8192;
// Below the USB tasks, so a transfer's answer is never kept waiting by the writer.
constexpr UBaseType_t kPriority = 5;

// The file's name without its extension, for the screen.
void displayName(const char* file, char* out, size_t size) {
  std::snprintf(out, size, "%s", file);
  char* dot = std::strrchr(out, '.');
  if (dot && dot != out) *dot = '\0';
}

}  // namespace

bool UsbTransport::control(uint8_t requestType, uint8_t request, uint8_t* data, int length,
                           uint32_t timeoutMs) {
  return platform::usbPicobootControl(requestType, request, data, length, timeoutMs);
}

bool UsbTransport::bulkOut(const uint8_t* data, int length, uint32_t timeoutMs) {
  return platform::usbPicobootOut(data, length, timeoutMs);
}

int UsbTransport::bulkIn(uint8_t* out, int capacity, uint32_t timeoutMs) {
  return platform::usbPicobootIn(out, capacity, timeoutMs);
}

esp_err_t Worker::begin() {
  lock_ = xSemaphoreCreateMutex();
  if (!lock_) return ESP_ERR_NO_MEM;
  scanLocal();
  if (xTaskCreatePinnedToCore(taskEntry, "cards", kStackBytes, this, kPriority, &task_, 1) !=
      pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

cards::LinkStatus Worker::link() const {
  const platform::PicobootStatus usb = platform::usbPicobootStatus();
  cards::LinkStatus out;
  out.vid = usb.vid;
  out.pid = usb.pid;
  if (usb.ready) {
    out.link = cards::Link::BootRom;
  } else if (usb.attached && !(usb.vid == cards::picoboot::kVendorId &&
                               usb.pid == cards::picoboot::kProductIdRp2040)) {
    out.link = cards::Link::Other;
  } else {
    // Nothing there, or a boot ROM whose conversation broke. Either way the next step is
    // the same: reset the Computer with its slot empty, which is what "none" asks for.
    out.link = cards::Link::None;
  }
  return out;
}

bool Worker::sdCard() const { return platform::sdMounted(); }

void Worker::scanLocal() {
  if (platform::sdMounted()) files_.scan(platform::kSdMountPoint);
}

bool Worker::startWrite(const cards::WriteSource& source) {
  if (!lock_ || source.kind != cards::WriteSource::Kind::LocalFile) return false;
  cards::LocalFile file;
  char path[sizeof(path_)];
  if (!files_.file(source.index, file) || !files_.path(source.index, path, sizeof(path))) {
    return false;
  }
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && request_ == Request::None;
  if (free) {
    std::memcpy(path_, path, sizeof(path_));
    status_ = cards::JobStatus();
    status_.kind = cards::JobKind::Write;
    status_.running = true;
    status_.phase = cards::WritePhase::Checking;
    displayName(file.name, status_.name, sizeof(status_.name));
    request_ = Request::Write;
  }
  xSemaphoreGive(lock_);
  if (free) xTaskNotifyGive(task_);
  return free;
}

cards::JobStatus Worker::job() const {
  if (!lock_) return cards::JobStatus();
  xSemaphoreTake(lock_, portMAX_DELAY);
  const cards::JobStatus copy = status_;
  xSemaphoreGive(lock_);
  return copy;
}

bool Worker::restartComputer() {
  if (!lock_ || link().link != cards::Link::BootRom) return false;
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && request_ == Request::None;
  if (free) request_ = Request::Restart;
  xSemaphoreGive(lock_);
  if (free) xTaskNotifyGive(task_);
  return free;
}

void Worker::onWriteProgress(cards::WritePhase phase, uint32_t done, uint32_t total) {
  // Done and Failed are set with the result, once the job is really over.
  if (phase == cards::WritePhase::Done || phase == cards::WritePhase::Failed) return;
  xSemaphoreTake(lock_, portMAX_DELAY);
  status_.phase = phase;
  status_.done = done;
  status_.total = total;
  xSemaphoreGive(lock_);
}

void Worker::write() {
  cards::WriteResult result;
  if (!file_.open(path_)) {
    result.error = cards::WriteError::File;
    result.fileError = cards::Uf2Error::Read;
  } else {
    // Named as the observer, because the base is private and the emplace can't see it.
    cards::WriteObserver* observer = this;
    writer_.emplace(transport_, file_, observer);
    result = writer_->run();
    writer_.reset();
    file_.close();
  }
  ESP_LOGI(kTag, "write of %s: error %d file %d status %lu at %08lx", path_,
           static_cast<int>(result.error), static_cast<int>(result.fileError),
           static_cast<unsigned long>(result.deviceStatus),
           static_cast<unsigned long>(result.address));
  xSemaphoreTake(lock_, portMAX_DELAY);
  status_.result = result;
  status_.phase = result.ok() ? cards::WritePhase::Done : cards::WritePhase::Failed;
  status_.running = false;
  xSemaphoreGive(lock_);
}

void Worker::run() {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    xSemaphoreTake(lock_, portMAX_DELAY);
    const Request request = request_;
    request_ = Request::None;
    xSemaphoreGive(lock_);
    if (request == Request::Write) {
      write();
    } else if (request == Request::Restart) {
      cards::picoboot::Session session(transport_);
      if (session.reset()) session.reboot();
    }
  }
}

void Worker::taskEntry(void* self) { static_cast<Worker*>(self)->run(); }

}  // namespace wscards
