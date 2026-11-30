// The worker's network jobs: looking for networks, joining one, fetching the catalogue,
// fetching a firmware. They run on the worker task, one at a time, and never alongside a
// card being written.
#include <sys/stat.h>

#include <cstdio>
#include <cstring>

#include "cards/catalog.h"
#include "cards/sha256.h"
#include "cards_store.h"
#include "cards_worker.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "platform/clock.h"
#include "platform/http_fetch.h"
#include "platform/sd_card.h"
#include "platform/wifi.h"

namespace wscards {
namespace {

constexpr const char* kTag = "net";
// WiFi and a TLS connection take somewhere over a hundred kilobytes between them, and a
// big subsystem started on too little has crashed this board before
// (docs/bluetooth-midi-notes.md). These are a first guess, to be set from what the board
// measures.
constexpr uint32_t kWifiMinFreeBytes = 110 * 1024;
constexpr uint32_t kWifiMinBlockBytes = 32 * 1024;
constexpr int kJoinTries = 3;
constexpr uint32_t kJoinTimeoutMs = 15000;
constexpr uint32_t kProgressStepBytes = 16 * 1024;
constexpr uint32_t kRssiIntervalMs = 2000;
// How long a join waits for the time, so what it then writes to the SD card is dated.
constexpr uint32_t kClockWaitMs = 4000;

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void sdPath(char* out, size_t size, const char* relative) {
  std::snprintf(out, size, "%s/%s", platform::kSdMountPoint, relative);
}

// FAT won't rename over a file that's there.
bool replaceFile(const char* from, const char* to) {
  std::remove(to);
  return std::rename(from, to) == 0;
}

// A download on its way to a file, hashed as it goes when there's a hash to check.
struct Download {
  std::FILE* file = nullptr;
  cards::Sha256* hash = nullptr;
  void (*progress)(uint32_t done, uint32_t total, void* context) = nullptr;
  void* context = nullptr;
  uint32_t total = 0;
  uint32_t done = 0;
  uint32_t reported = 0;
  uint32_t most = 0;  // the most it may be, or 0 for any size
  bool writeFailed = false;
  bool tooBig = false;
};

bool onStart(const platform::HttpResult& soFar, void* context) {
  auto* download = static_cast<Download*>(context);
  download->total = soFar.contentLength > 0 ? static_cast<uint32_t>(soFar.contentLength) : 0;
  if (download->most && soFar.contentLength > static_cast<int64_t>(download->most)) {
    download->tooBig = true;
    return false;
  }
  if (download->progress) download->progress(0, download->total, download->context);
  return true;
}

bool onData(const uint8_t* data, int length, void* context) {
  auto* download = static_cast<Download*>(context);
  if (download->most && download->done + static_cast<uint32_t>(length) > download->most) {
    download->tooBig = true;
    return false;
  }
  if (std::fwrite(data, 1, static_cast<size_t>(length), download->file) !=
      static_cast<size_t>(length)) {
    download->writeFailed = true;
    return false;
  }
  if (download->hash) download->hash->update(data, static_cast<size_t>(length));
  download->done += static_cast<uint32_t>(length);
  if (download->progress && download->done - download->reported >= kProgressStepBytes) {
    download->reported = download->done;
    download->progress(download->done, download->total, download->context);
  }
  return true;
}

// Fetches `url` to `path` by way of "<path>.part", which only takes the file's place when
// the whole of it arrived and, when `hash` is given, its hash is `sha256`. One bigger than
// `download.most` is stopped, and is Damaged. `etag` is sent
// if not empty, and the new one written back.
cards::NetError fetchToFile(const char* url, const char* path, char* etag, size_t etagSize,
                            const char* sha256, Download& download, int& httpStatus,
                            bool& unchanged) {
  unchanged = false;
  char part[128];
  if (std::snprintf(part, sizeof(part), "%s.part", path) >= static_cast<int>(sizeof(part))) {
    return cards::NetError::SdCard;
  }
  download.file = std::fopen(part, "wb");
  if (!download.file) return cards::NetError::SdCard;
  std::setvbuf(download.file, nullptr, _IOFBF, 4096);
  cards::Sha256 hash;
  download.hash = sha256 ? &hash : nullptr;

  const platform::HttpResult result =
      platform::httpGet(url, etag ? etag : "", onStart, onData, &download);
  const bool closed = std::fclose(download.file) == 0;
  download.file = nullptr;
  httpStatus = result.status;
  ESP_LOGI(kTag, "fetch: err %s, status %d, %lld of %lld bytes", esp_err_to_name(result.err),
           result.status, static_cast<long long>(result.received),
           static_cast<long long>(result.contentLength));

  cards::NetError error = cards::NetError::None;
  if (result.notModified()) {
    unchanged = true;
  } else if (download.tooBig) {
    error = cards::NetError::Damaged;
  } else if (download.writeFailed || (result.ok() && !closed)) {
    error = cards::NetError::SdCard;
  } else if (result.err != ESP_OK) {
    error = cards::NetError::Connection;
  } else if (result.status != 200) {
    error = cards::NetError::Server;
  } else if (result.contentLength > 0 && result.received != result.contentLength) {
    error = cards::NetError::Connection;
  } else if (sha256) {
    uint8_t digest[cards::Sha256::kDigestBytes];
    hash.finish(digest);
    if (!cards::Sha256::matchesHex(digest, sha256)) error = cards::NetError::Damaged;
  }
  if (error != cards::NetError::None || unchanged) {
    std::remove(part);
    return error;
  }
  if (!replaceFile(part, path)) {
    std::remove(part);
    return cards::NetError::SdCard;
  }
  if (etag && etagSize) std::snprintf(etag, etagSize, "%s", result.etag);
  return cards::NetError::None;
}

}  // namespace

cards::NetStatus Worker::net() const {
  cards::NetStatus out;
  if (!lock_) return out;
  xSemaphoreTake(lock_, portMAX_DELAY);
  std::memcpy(out.saved, savedSsid_, sizeof(out.saved));
  const bool joining = joiningSsid_[0] != '\0';
  if (joining) std::memcpy(out.ssid, joiningSsid_, sizeof(out.ssid));
  xSemaphoreGive(lock_);
  if (joining) {
    out.state = cards::NetState::Joining;
  } else if (platform::wifiConnected()) {
    out.state = cards::NetState::Joined;
    platform::wifiSsid(out.ssid, sizeof(out.ssid));
    const uint32_t now = nowMs();
    if (rssi_ == 0 || now - rssiAtMs_ >= kRssiIntervalMs) {
      rssi_ = platform::wifiRssi();
      rssiAtMs_ = now;
    }
    out.rssi = rssi_;
  } else if (platform::wifiStarted()) {
    out.state = cards::NetState::On;
  }
  return out;
}

cards::NetJob Worker::netJob() const {
  if (!lock_) return cards::NetJob();
  xSemaphoreTake(lock_, portMAX_DELAY);
  const cards::NetJob copy = net_;
  xSemaphoreGive(lock_);
  return copy;
}

int Worker::networkCount() const {
  if (!lock_) return 0;
  xSemaphoreTake(lock_, portMAX_DELAY);
  const int count = networkCount_;
  xSemaphoreGive(lock_);
  return count;
}

bool Worker::network(int index, cards::Network& out) const {
  if (!lock_) return false;
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool found = index >= 0 && index < networkCount_;
  if (found) out = networks_[index];
  xSemaphoreGive(lock_);
  return found;
}

uint32_t Worker::firmwareChanges() const {
  if (!lock_) return 0;
  xSemaphoreTake(lock_, portMAX_DELAY);
  const uint32_t count = firmwareChanges_;
  xSemaphoreGive(lock_);
  return count;
}

// Marks a network job as running and hands it to the worker, unless something is.
bool Worker::queueNet(Request request, cards::NetJobKind kind, const char* name) {
  if (!lock_) return false;
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && !net_.running && request_ == Request::None;
  if (free) {
    net_ = cards::NetJob();
    net_.kind = kind;
    net_.running = true;
    std::snprintf(net_.name, sizeof(net_.name), "%s", name);
    request_ = request;
  }
  xSemaphoreGive(lock_);
  if (free) xTaskNotifyGive(task_);
  return free;
}

bool Worker::startScan() { return queueNet(Request::Scan, cards::NetJobKind::Scan, ""); }

bool Worker::startJoin(const char* ssid, const char* password) {
  if (!ssid || !ssid[0] || std::strlen(ssid) > 32) return false;
  if (password && std::strlen(password) > cards::kMaxPassword) return false;
  // The job's arguments are set before it's queued. Only the UI task starts jobs, and the
  // worker only reads them once it has been given this one, so nothing else is using them.
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && !net_.running && request_ == Request::None;
  if (free) {
    std::snprintf(joinSsid_, sizeof(joinSsid_), "%s", ssid);
    joinUseSaved_ = password == nullptr;
    std::snprintf(joinPassword_, sizeof(joinPassword_), "%s", password ? password : "");
  }
  xSemaphoreGive(lock_);
  return free && queueNet(Request::Join, cards::NetJobKind::Join, ssid);
}

void Worker::wifiOff() { queue(Request::WifiOff); }

bool Worker::startUpdate() { return queueNet(Request::Update, cards::NetJobKind::Update, ""); }

bool Worker::startDownload(const cards::WriteSource& source) {
  if (source.kind != cards::WriteSource::Kind::CatalogCard) return false;
  cards::CardEntry entry;
  if (!card(source.index, entry) || source.variant < 0 || source.variant >= entry.firmwares) {
    return false;
  }
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && !net_.running && request_ == Request::None;
  if (free) downloadSource_ = source;
  xSemaphoreGive(lock_);
  return free && queueNet(Request::Download, cards::NetJobKind::Download, entry.title);
}

bool Worker::startReadme(int cardIndex) {
  cards::CardEntry entry;
  if (!card(cardIndex, entry)) return false;
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && !net_.running && request_ == Request::None;
  if (free) readmeCard_ = cardIndex;
  xSemaphoreGive(lock_);
  return free && queueNet(Request::Readme, cards::NetJobKind::Readme, entry.title);
}

void Worker::finishNet(cards::NetError error, int httpStatus, bool unchanged) {
  xSemaphoreTake(lock_, portMAX_DELAY);
  net_.error = error;
  net_.httpStatus = httpStatus;
  net_.unchanged = unchanged;
  net_.running = false;
  xSemaphoreGive(lock_);
  ESP_LOGI(kTag, "job done: error %d, status %d, free %lu, lowest %lu, stack spare %d",
           static_cast<int>(error), httpStatus,
           static_cast<unsigned long>(esp_get_free_heap_size()),
           static_cast<unsigned long>(esp_get_minimum_free_heap_size()), stackFree());
}

void Worker::netProgress(uint32_t done, uint32_t total) {
  xSemaphoreTake(lock_, portMAX_DELAY);
  net_.done = done;
  net_.total = total;
  xSemaphoreGive(lock_);
}

// Starts the radio if it isn't going, as long as there's the memory for it.
bool Worker::startRadio(cards::NetError& error) {
  if (!platform::wifiStarted()) {
    const uint32_t free = esp_get_free_heap_size();
    const uint32_t block =
        static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT));
    ESP_LOGI(kTag, "before WiFi: free %lu, biggest block %lu", static_cast<unsigned long>(free),
             static_cast<unsigned long>(block));
    if (free < kWifiMinFreeBytes || block < kWifiMinBlockBytes) {
      error = cards::NetError::NoMemory;
      return false;
    }
  }
  if (platform::wifiStart() != ESP_OK) {
    error = cards::NetError::JoinFailed;
    return false;
  }
  return true;
}

bool Worker::join(const char* ssid, const char* password, bool remember,
                  cards::NetError& error) {
  if (!startRadio(error)) return false;
  xSemaphoreTake(lock_, portMAX_DELAY);
  std::snprintf(joiningSsid_, sizeof(joiningSsid_), "%s", ssid);
  xSemaphoreGive(lock_);
  const platform::WifiFailure failure =
      platform::wifiConnect(ssid, password, kJoinTries, kJoinTimeoutMs);
  xSemaphoreTake(lock_, portMAX_DELAY);
  joiningSsid_[0] = '\0';
  xSemaphoreGive(lock_);
  switch (failure) {
    case platform::WifiFailure::None:
      break;
    case platform::WifiFailure::NotFound:
      error = cards::NetError::NotFound;
      return false;
    case platform::WifiFailure::WrongPassword:
      error = cards::NetError::WrongPassword;
      return false;
    default:
      error = cards::NetError::JoinFailed;
      return false;
  }
  // Not having the time isn't a failed join: files just keep the 1980 date.
  platform::clockSyncFromNetwork(kClockWaitMs);
  if (remember) {
    WifiLogin login;
    std::snprintf(login.ssid, sizeof(login.ssid), "%s", ssid);
    std::snprintf(login.password, sizeof(login.password), "%s", password);
    saveWifi(login);
    xSemaphoreTake(lock_, portMAX_DELAY);
    std::memcpy(savedSsid_, login.ssid, sizeof(savedSsid_));
    xSemaphoreGive(lock_);
  }
  return true;
}

// For the jobs that need the internet: joins the network remembered from last time,
// unless one is joined already.
bool Worker::joinRemembered(cards::NetError& error) {
  if (platform::wifiConnected()) return true;
  WifiLogin login;
  if (!loadWifi(login)) {
    error = cards::NetError::NoNetwork;
    return false;
  }
  return join(login.ssid, login.password, false, error);
}

void Worker::scan() {
  cards::NetError error = cards::NetError::None;
  platform::WifiNetwork found[cards::kMaxNetworks];
  int count = 0;
  if (startRadio(error)) {
    count = platform::wifiScan(found, cards::kMaxNetworks);
    if (count < 0) {
      error = cards::NetError::JoinFailed;
      count = 0;
    }
  }
  xSemaphoreTake(lock_, portMAX_DELAY);
  networkCount_ = count;
  for (int i = 0; i < count; ++i) {
    std::memcpy(networks_[i].ssid, found[i].ssid, sizeof(networks_[i].ssid));
    networks_[i].rssi = found[i].rssi;
    networks_[i].open = found[i].open;
  }
  xSemaphoreGive(lock_);
  finishNet(error);
}

void Worker::joinJob() {
  cards::NetError error = cards::NetError::None;
  char password[sizeof(joinPassword_)];
  std::memcpy(password, joinPassword_, sizeof(password));
  if (joinUseSaved_) {
    WifiLogin login;
    if (loadWifi(login) && std::strcmp(login.ssid, joinSsid_) == 0) {
      std::memcpy(password, login.password, sizeof(password));
    }
  }
  join(joinSsid_, password, true, error);
  std::memset(password, 0, sizeof(password));
  std::memset(joinPassword_, 0, sizeof(joinPassword_));
  finishNet(error);
}

void Worker::update() {
  cards::NetError error = cards::NetError::None;
  if (!platform::sdMounted()) {
    finishNet(cards::NetError::SdCard);
    return;
  }
  if (!joinRemembered(error)) {
    finishNet(error);
    return;
  }
  char folder[48];
  char json[64];
  char etagPath[64];
  sdPath(folder, sizeof(folder), cards::kCardsFolder);
  sdPath(json, sizeof(json), cards::kCatalogFile);
  sdPath(etagPath, sizeof(etagPath), cards::kCatalogEtagFile);
  mkdir(folder, 0775);

  // The ETag only means anything while the catalogue it came with is still there.
  char etag[72] = "";
  struct stat info;
  if (stat(json, &info) == 0) {
    if (std::FILE* file = std::fopen(etagPath, "r")) {
      if (!std::fgets(etag, sizeof(etag), file)) etag[0] = '\0';
      std::fclose(file);
      etag[std::strcspn(etag, "\r\n")] = '\0';
    }
  }

  Download download;
  download.context = this;
  download.progress = [](uint32_t done, uint32_t total, void* self) {
    static_cast<Worker*>(self)->netProgress(done, total);
  };
  int httpStatus = 0;
  bool unchanged = false;
  error = fetchToFile(cards::kCatalogUrl, json, etag, sizeof(etag), nullptr, download, httpStatus,
                      unchanged);
  if (error != cards::NetError::None || unchanged) {
    finishNet(error, httpStatus, unchanged);
    return;
  }
  if (std::FILE* file = std::fopen(etagPath, "w")) {
    std::fputs(etag, file);
    std::fclose(file);
  }
  // The index was made from the old catalogue.
  char index[64];
  sdPath(index, sizeof(index), cards::kIndexFile);
  std::remove(index);

  // The fingerprints go with the catalogue. Small, and not worth failing the update over.
  char fingerprints[64];
  sdPath(fingerprints, sizeof(fingerprints), cards::kFingerprintsFile);
  Download second;
  int secondStatus = 0;
  bool secondUnchanged = false;
  fetchToFile(cards::kFingerprintsUrl, fingerprints, nullptr, 0, nullptr, second, secondStatus,
              secondUnchanged);

  loadCatalog();
  // What arrived has to be a catalogue this can read.
  const bool readable = catalog().state == cards::CatalogState::Ready;
  finishNet(readable ? cards::NetError::None : cards::NetError::Damaged, httpStatus);
}

void Worker::download() {
  cards::NetError error = cards::NetError::None;
  char url[cards::kFirmwareUrlLength + 1] = "";
  char sha256[65] = "";
  char path[112] = "";
  xSemaphoreTake(catalogLock_, portMAX_DELAY);
  const bool found = index_.read(downloadSource_.index, detail_) &&
                     downloadSource_.variant >= 0 &&
                     downloadSource_.variant < detail_.firmwareCount;
  if (found) {
    const cards::CardFirmware& firmware = detail_.firmwares[downloadSource_.variant];
    std::memcpy(url, firmware.url, sizeof(url));
    std::memcpy(sha256, firmware.sha256, sizeof(sha256));
  }
  xSemaphoreGive(catalogLock_);
  if (!found || !platform::sdMounted() ||
      !cards::firmwarePath(platform::kSdMountPoint, sha256, path, sizeof(path))) {
    finishNet(cards::NetError::SdCard);
    return;
  }
  if (!joinRemembered(error)) {
    finishNet(error);
    return;
  }
  char folder[48];
  sdPath(folder, sizeof(folder), cards::kCardsFolder);
  mkdir(folder, 0775);
  sdPath(folder, sizeof(folder), cards::kFirmwareFolder);
  mkdir(folder, 0775);

  Download download;
  download.context = this;
  download.progress = [](uint32_t done, uint32_t total, void* self) {
    static_cast<Worker*>(self)->netProgress(done, total);
  };
  int httpStatus = 0;
  bool unchanged = false;
  error = fetchToFile(url, path, nullptr, 0, sha256, download, httpStatus, unchanged);
  if (error == cards::NetError::None) {
    netProgress(download.done, download.total);
    xSemaphoreTake(lock_, portMAX_DELAY);
    if (downloadSource_.index >= 0 && downloadSource_.index < cards::CatalogIndex::kMaxCards) {
      onSd_[downloadSource_.index] =
          static_cast<uint8_t>(onSd_[downloadSource_.index] | 1u << downloadSource_.variant);
    }
    ++firmwareChanges_;
    xSemaphoreGive(lock_);
  }
  finishNet(error, httpStatus);
}

// The README of a card whose panel says nothing, to wscards/readme/<id>.md. There's no
// hash to check it against, but its address names the commit it's from.
void Worker::readme() {
  cards::NetError error = cards::NetError::None;
  char url[cards::kFirmwareUrlLength + 1] = "";
  char path[112] = "";
  xSemaphoreTake(catalogLock_, portMAX_DELAY);
  const bool found = index_.read(readmeCard_, detail_) && detail_.hasReadme() &&
                     cards::readmePath(platform::kSdMountPoint, detail_.id, path, sizeof(path));
  if (found) std::memcpy(url, detail_.readmeUrl, sizeof(url));
  xSemaphoreGive(catalogLock_);
  if (!found || !platform::sdMounted()) {
    finishNet(cards::NetError::SdCard);
    return;
  }
  if (!joinRemembered(error)) {
    finishNet(error);
    return;
  }
  char folder[48];
  sdPath(folder, sizeof(folder), cards::kCardsFolder);
  mkdir(folder, 0775);
  sdPath(folder, sizeof(folder), cards::kReadmeFolder);
  mkdir(folder, 0775);

  Download download;
  download.most = cards::kMaxReadmeBytes;
  int httpStatus = 0;
  bool unchanged = false;
  error = fetchToFile(url, path, nullptr, 0, nullptr, download, httpStatus, unchanged);
  if (error == cards::NetError::None) {
    xSemaphoreTake(lock_, portMAX_DELAY);
    ++firmwareChanges_;
    xSemaphoreGive(lock_);
  }
  finishNet(error, httpStatus);
}

}  // namespace wscards
