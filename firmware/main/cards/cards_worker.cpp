#include "cards_worker.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

#include "cards/fingerprints.h"
#include "cards/panel.h"
#include "cards/readme_text.h"
#include "cards/scores.h"
#include "cards/sha256.h"
#include "cards_store.h"
#include "esp_log.h"
#include "platform/sd_card.h"
#include "platform/usb_picoboot.h"
#include "platform/wifi.h"

namespace wscards {
namespace {

constexpr const char* kTag = "worker";
// uf2Check and the FAT driver under it each want a 512-byte block and more on the stack,
// and a TLS handshake, which runs on whichever task asked for the download, wants more
// than both: Espressif's HTTPS example gives its task 8KB for that alone.
constexpr uint32_t kStackBytes = 12288;
// Below the USB tasks, so a transfer's answer is never kept waiting by the writer.
constexpr UBaseType_t kPriority = 5;

// How many firmware files the SD card is looked through for. More than the catalogue has
// by a wide margin; any beyond it just don't show as being there.
constexpr int kMaxFirmwareFiles = 768;

// The first 16 hex characters of a hash, as a number: enough to tell every firmware in a
// catalogue apart, at a tenth of the memory.
bool hashPrefix(const char* hex, uint64_t& out) {
  uint64_t value = 0;
  for (int i = 0; i < 16; ++i) {
    const char c = hex[i];
    int digit;
    if (c >= '0' && c <= '9') {
      digit = c - '0';
    } else if (c >= 'a' && c <= 'f') {
      digit = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
      digit = c - 'A' + 10;
    } else {
      return false;
    }
    value = value << 4 | static_cast<uint64_t>(digit);
  }
  out = value;
  return true;
}

uint32_t fileBytes(const char* path) {
  struct stat info;
  if (stat(path, &info) != 0 || !S_ISREG(info.st_mode)) return 0;
  return static_cast<uint32_t>(info.st_size);
}

bool fileExists(const char* path) {
  struct stat info;
  return stat(path, &info) == 0 && S_ISREG(info.st_mode);
}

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
  catalogLock_ = xSemaphoreCreateMutex();
  if (!lock_ || !catalogLock_) return ESP_ERR_NO_MEM;
  scanLocal();
  WifiLogin login;
  if (loadWifi(login)) std::memcpy(savedSsid_, login.ssid, sizeof(savedSsid_));
  if (xTaskCreatePinnedToCore(taskEntry, "cards", kStackBytes, this, kPriority, &task_, 1) !=
      pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  // The catalogue takes a few seconds to read, so the screens come up without it.
  queue(Request::Catalog);
  return ESP_OK;
}

int Worker::stackFree() const {
  return task_ ? static_cast<int>(uxTaskGetStackHighWaterMark(task_)) : -1;
}

bool Worker::queue(Request request) {
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && !net_.running && request_ == Request::None;
  if (free) request_ = request;
  xSemaphoreGive(lock_);
  if (free) xTaskNotifyGive(task_);
  return free;
}

void Worker::setCatalog(cards::CatalogState state, uint32_t done, uint32_t total) {
  xSemaphoreTake(lock_, portMAX_DELAY);
  catalog_.state = state;
  catalog_.done = done;
  catalog_.total = total;
  catalog_.cards = state == cards::CatalogState::Ready ? index_.count() : 0;
  xSemaphoreGive(lock_);
}

void Worker::onCatalogProgress(uint32_t done, uint32_t total, void* self) {
  static_cast<Worker*>(self)->setCatalog(cards::CatalogState::Building, done, total);
}

cards::CatalogStatus Worker::catalog() const {
  if (!lock_) return cards::CatalogStatus();
  xSemaphoreTake(lock_, portMAX_DELAY);
  const cards::CatalogStatus copy = catalog_;
  xSemaphoreGive(lock_);
  return copy;
}

bool Worker::card(int index, cards::CardEntry& out) const {
  if (catalog().state != cards::CatalogState::Ready) return false;
  xSemaphoreTake(catalogLock_, portMAX_DELAY);
  const cards::CardEntry* entry = index_.entry(index);
  if (entry) out = *entry;
  xSemaphoreGive(catalogLock_);
  return entry != nullptr;
}

uint8_t Worker::cardOnSd(int index) const {
  if (index < 0 || index >= cards::CatalogIndex::kMaxCards) return 0;
  return catalog().state == cards::CatalogState::Ready ? onSd_[index] : 0;
}

bool Worker::cardDetail(int index, cards::CardDetail& out) {
  if (catalog().state != cards::CatalogState::Ready) return false;
  xSemaphoreTake(catalogLock_, portMAX_DELAY);
  const bool ok = index_.read(index, out);
  xSemaphoreGive(catalogLock_);
  return ok;
}

bool Worker::cardPanel(const cards::CardDetail& card, cards::CardPanel& out) {
  if (catalog().state != cards::CatalogState::Ready) return false;
  char path[64];
  std::snprintf(path, sizeof(path), "%s/%s", platform::kSdMountPoint, cards::kPanelsFile);
  // The lock keeps a catalogue update from replacing panels.txt while it's read.
  xSemaphoreTake(catalogLock_, portMAX_DELAY);
  const bool ok = out.read(path, card);
  xSemaphoreGive(catalogLock_);
  return ok;
}

bool Worker::readmeText(const cards::CardDetail& card, char* out, int size) {
  if (size > 0) out[0] = '\0';
  char path[112];
  if (!cards::readmePath(platform::kSdMountPoint, card.id, path, sizeof(path))) return false;
  std::FILE* file = std::fopen(path, "rb");
  if (!file) return false;
  // More than any card's README so far; a longer one is shown as far as this goes.
  constexpr size_t kMost = 24 * 1024;
  std::unique_ptr<char[]> markdown(new (std::nothrow) char[kMost + 1]);
  size_t got = 0;
  if (markdown) got = std::fread(markdown.get(), 1, kMost, file);
  const bool good = markdown && !std::ferror(file);
  std::fclose(file);
  if (!good) return false;
  markdown[got] = '\0';
  cards::readmeToText(markdown.get(), out, size);
  return true;
}

uint8_t Worker::cardScore(int index) const {
  if (index < 0 || index >= cards::CatalogIndex::kMaxCards) return 0;
  return catalog().state == cards::CatalogState::Ready ? scores_[index] : 0;
}

bool Worker::setCardScore(int index, const cards::CardDetail& card, uint8_t stars) {
  if (index < 0 || index >= cards::CatalogIndex::kMaxCards || !card.id[0]) return false;
  if (catalog().state != cards::CatalogState::Ready || !platform::sdMounted()) return false;
  if (stars > cards::kMaxStars) stars = cards::kMaxStars;
  if (scores_[index] == stars) return true;
  char path[64];
  char temp[68];
  std::snprintf(path, sizeof(path), "%s/%s", platform::kSdMountPoint, cards::kScoresFile);
  std::snprintf(temp, sizeof(temp), "%s.new", path);
  std::FILE* out = std::fopen(temp, "wb");
  if (!out) return false;
  std::FILE* in = std::fopen(path, "rb");
  bool ok = cards::rewriteScores(in, out, card.id, stars);
  if (in) std::fclose(in);
  ok = std::fclose(out) == 0 && ok;
  if (!ok || !cards::replaceFile(temp, path)) {
    std::remove(temp);
    ESP_LOGW(kTag, "couldn't write %s", path);
    return false;
  }
  scores_[index] = stars;
  ++scoreChanges_;
  return true;
}

uint32_t Worker::scoreChanges() const { return scoreChanges_; }

int Worker::noteText(const cards::CardDetail& card, char* out, int size, bool& cut) {
  cut = false;
  if (size > 0) out[0] = '\0';
  char path[112];
  if (!cards::notePath(platform::kSdMountPoint, card.id, path, sizeof(path))) return -1;
  std::FILE* file = std::fopen(path, "rb");
  if (!file) return fileExists(path) ? -1 : 0;
  // Accented letters take two bytes and become one, so read twice what can be shown.
  constexpr size_t kMost = 2 * cards::kMaxNoteBytes;
  std::unique_ptr<char[]> raw(new (std::nothrow) char[kMost + 1]);
  size_t got = 0;
  if (raw) got = std::fread(raw.get(), 1, kMost + 1, file);
  const bool good = raw && !std::ferror(file);
  std::fclose(file);
  if (!good) return -1;
  const bool more = got > kMost;
  if (more) got = kMost;
  const int length = cards::foldPlainText(raw.get(), static_cast<int>(got), out, size, cut);
  cut = cut || more;
  return length;
}

bool Worker::saveNote(const cards::CardDetail& card, const char* text) {
  if (!platform::sdMounted()) return false;
  char path[112];
  if (!cards::notePath(platform::kSdMountPoint, card.id, path, sizeof(path))) return false;
  if (!text || !text[0]) {
    std::remove(path);
    return !fileExists(path);
  }
  char folder[64];
  std::snprintf(folder, sizeof(folder), "%s/%s", platform::kSdMountPoint, cards::kNotesFolder);
  mkdir(folder, 0775);
  const bool ok =
      cards::writeFileReplacing(path, text, static_cast<uint32_t>(std::strlen(text)));
  if (!ok) ESP_LOGW(kTag, "couldn't write %s", path);
  return ok;
}

uint32_t Worker::noteBytes(const cards::CardDetail& card) const {
  char path[112];
  if (!cards::notePath(platform::kSdMountPoint, card.id, path, sizeof(path))) return 0;
  return fileBytes(path);
}

uint32_t Worker::firmwareBytes(const char* sha256) const {
  char path[112];
  if (!cards::firmwarePath(platform::kSdMountPoint, sha256, path, sizeof(path))) return 0;
  return fileBytes(path);
}

// Reads the firmware folder once and notes, for each card, which of its firmwares are in
// it. Asking the SD card about each file by name would walk the folder a hundred and
// fifty times over. Each card's stars are looked up from scores.txt on the same pass.
void Worker::findFirmwareOnSd() {
  std::memset(onSd_, 0, sizeof(onSd_));
  std::memset(scores_, 0, sizeof(scores_));
  cards::ScoreTable scores;
  {
    char path[64];
    std::snprintf(path, sizeof(path), "%s/%s", platform::kSdMountPoint, cards::kScoresFile);
    std::FILE* file = std::fopen(path, "rb");
    if (!scores.load(file)) ESP_LOGW(kTag, "no memory for the scores");
    if (file) std::fclose(file);
  }
  std::unique_ptr<uint64_t[]> present(new (std::nothrow) uint64_t[kMaxFirmwareFiles]);
  if (!present) return;
  int count = 0;
  char folder[48];
  std::snprintf(folder, sizeof(folder), "%s/%s", platform::kSdMountPoint, cards::kFirmwareFolder);
  if (DIR* dir = opendir(folder)) {
    while (dirent* entry = readdir(dir)) {
      // "<64 hex characters>.uf2"
      const char* name = entry->d_name;
      if (std::strlen(name) != 68 || count == kMaxFirmwareFiles) continue;
      if (hashPrefix(name, present[count])) ++count;
    }
    closedir(dir);
  }
  std::sort(present.get(), present.get() + count);

  const int cards = index_.count();
  for (int i = 0; i < cards; ++i) {
    xSemaphoreTake(catalogLock_, portMAX_DELAY);
    uint8_t bits = 0;
    uint8_t stars = 0;
    if (index_.read(i, detail_)) {
      stars = scores.stars(detail_.id);
      for (int f = 0; f < detail_.firmwareCount; ++f) {
        uint64_t prefix = 0;
        if (hashPrefix(detail_.firmwares[f].sha256, prefix) &&
            std::binary_search(present.get(), present.get() + count, prefix)) {
          bits = static_cast<uint8_t>(bits | 1u << f);
        }
      }
    }
    onSd_[i] = bits;
    scores_[i] = stars;
    xSemaphoreGive(catalogLock_);
    if (i % 16 == 0) {
      setCatalog(cards::CatalogState::Building, static_cast<uint32_t>(i),
                 static_cast<uint32_t>(cards));
    }
  }
}

void Worker::loadCatalog() {
  char json[64];
  char index[64];
  char panels[64];
  std::snprintf(json, sizeof(json), "%s/%s", platform::kSdMountPoint, cards::kCatalogFile);
  std::snprintf(index, sizeof(index), "%s/%s", platform::kSdMountPoint, cards::kIndexFile);
  std::snprintf(panels, sizeof(panels), "%s/%s", platform::kSdMountPoint, cards::kPanelsFile);

  xSemaphoreTake(catalogLock_, portMAX_DELAY);
  index_.close();
  xSemaphoreGive(catalogLock_);

  const uint32_t jsonBytes = platform::sdMounted() ? fileBytes(json) : 0;
  if (jsonBytes == 0) {
    setCatalog(cards::CatalogState::Missing);
    return;
  }
  setCatalog(cards::CatalogState::Building, 0, jsonBytes);
  bool built = false;
  // The panels are made with the index, so one without the other is made again.
  if (!cards::catalogIndexIsCurrent(index, jsonBytes) || !fileExists(panels)) {
    const cards::CatalogBuild build =
        cards::buildCatalogIndex(json, index, onCatalogProgress, this, panels);
    ESP_LOGI(kTag, "built the index: ok %d, %d cards, %d firmwares, %d left out, %d panels, "
             "%d READMEs", build.ok, build.cards, build.firmwares, build.skipped, build.panels,
             build.readmes);
    if (!build.ok) {
      setCatalog(cards::CatalogState::Broken);
      return;
    }
    built = true;
  }

  xSemaphoreTake(catalogLock_, portMAX_DELAY);
  bool open = index_.open(index);
  xSemaphoreGive(catalogLock_);
  if (!open && !built) {
    // It looked whole from its first and last lines, and wasn't. Make it again.
    if (cards::buildCatalogIndex(json, index, onCatalogProgress, this, panels).ok) {
      xSemaphoreTake(catalogLock_, portMAX_DELAY);
      open = index_.open(index);
      xSemaphoreGive(catalogLock_);
    }
  }
  if (!open) {
    setCatalog(cards::CatalogState::Broken);
    return;
  }
  findFirmwareOnSd();
  setCatalog(cards::CatalogState::Ready);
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
  if (!lock_) return false;
  char path[sizeof(path_)];
  char name[sizeof(status_.name)];
  if (source.kind == cards::WriteSource::Kind::LocalFile) {
    cards::LocalFile file;
    if (!files_.file(source.index, file) || !files_.path(source.index, path, sizeof(path))) {
      return false;
    }
    displayName(file.name, name, sizeof(name));
  } else {
    if (catalog().state != cards::CatalogState::Ready) return false;
    xSemaphoreTake(catalogLock_, portMAX_DELAY);
    bool found = index_.read(source.index, detail_) && source.variant >= 0 &&
                 source.variant < detail_.firmwareCount;
    if (found) {
      found = cards::firmwarePath(platform::kSdMountPoint,
                                  detail_.firmwares[source.variant].sha256, path, sizeof(path));
      std::snprintf(name, sizeof(name), "%s", detail_.title);
    }
    xSemaphoreGive(catalogLock_);
    if (!found || fileBytes(path) == 0) return false;
  }
  xSemaphoreTake(lock_, portMAX_DELAY);
  const bool free = !status_.running && !net_.running && request_ == Request::None;
  if (free) {
    std::memcpy(path_, path, sizeof(path_));
    status_ = cards::JobStatus();
    status_.kind = cards::JobKind::Write;
    status_.running = true;
    status_.phase = cards::WritePhase::Checking;
    std::memcpy(status_.name, name, sizeof(status_.name));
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
  return queue(Request::Restart);
}

bool Worker::startIdentify() {
  if (!lock_ || link().link != cards::Link::BootRom) return false;
  if (!queue(Request::Identify)) return false;
  cards::SlotInfo reading;
  reading.state = cards::SlotState::Reading;
  setSlot(reading);
  return true;
}

cards::SlotInfo Worker::slot() const {
  if (!lock_) return cards::SlotInfo();
  // What was found only holds while that Computer is still there.
  const bool there = link().link == cards::Link::BootRom;
  xSemaphoreTake(lock_, portMAX_DELAY);
  cards::SlotInfo copy = slot_;
  xSemaphoreGive(lock_);
  if (!there && copy.state != cards::SlotState::Failed &&
      copy.state != cards::SlotState::Reading) {
    copy = cards::SlotInfo();
  }
  return copy;
}

void Worker::setSlot(const cards::SlotInfo& info) {
  xSemaphoreTake(lock_, portMAX_DELAY);
  slot_ = info;
  xSemaphoreGive(lock_);
}

// Reads the first 16KB of the card, which is what the site's fingerprints are made from,
// and looks its hash up. Reading changes nothing on the card.
void Worker::identify() {
  cards::SlotInfo info;
  info.state = cards::SlotState::Failed;
  // A sector is too much for the task's stack.
  static uint8_t sector[cards::kSectorBytes];
  cards::picoboot::Session session(transport_);
  cards::Sha256 hash;
  bool read = session.reset() && session.exitXip();
  // Every byte the same is a blank card, or a slot with nothing in it.
  bool blank = true;
  uint8_t first = 0;
  for (uint32_t offset = 0; read && offset < cards::kFingerprintBytes;
       offset += cards::kSectorBytes) {
    read = session.read(cards::kFlashBase + offset, sector, cards::kSectorBytes);
    if (!read) break;
    if (offset == 0) first = sector[0];
    for (uint32_t i = 0; blank && i < cards::kSectorBytes; ++i) blank = sector[i] == first;
    hash.update(sector, cards::kSectorBytes);
  }
  if (!read) {
    ESP_LOGW(kTag, "reading the slot failed: status %lu",
             static_cast<unsigned long>(session.lastStatus()));
    setSlot(info);
    return;
  }
  if (blank) {
    info.state = cards::SlotState::Blank;
    setSlot(info);
    return;
  }
  uint8_t digest[cards::Sha256::kDigestBytes];
  char hex[cards::Sha256::kHexLength + 1];
  hash.finish(digest);
  cards::Sha256::toHex(digest, hex);
  char path[64];
  std::snprintf(path, sizeof(path), "%s/%s", platform::kSdMountPoint, cards::kFingerprintsFile);
  cards::FingerprintMatch match;
  switch (cards::findFingerprint(path, hex, match)) {
    case cards::FingerprintResult::Found:
      info.state = cards::SlotState::Known;
      std::memcpy(info.title, match.title, sizeof(info.title));
      std::memcpy(info.firmware, match.firmware, sizeof(info.firmware));
      info.cards = match.cards;
      break;
    case cards::FingerprintResult::NotListed:
      info.state = cards::SlotState::Unlisted;
      break;
    default:
      info.state = cards::SlotState::NoList;
      break;
  }
  ESP_LOGI(kTag, "slot: %s, state %d", hex, static_cast<int>(info.state));
  setSlot(info);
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
  // The radio off while a card is written: its memory back, and nothing else going on.
  platform::wifiStop();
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
    } else if (request == Request::Catalog) {
      loadCatalog();
    } else if (request == Request::Scan) {
      scan();
    } else if (request == Request::Join) {
      joinJob();
    } else if (request == Request::Update) {
      update();
    } else if (request == Request::Download) {
      download();
    } else if (request == Request::Readme) {
      readme();
    } else if (request == Request::WifiOff) {
      platform::wifiStop();
    } else if (request == Request::Identify) {
      identify();
    }
  }
}

void Worker::taskEntry(void* self) { static_cast<Worker*>(self)->run(); }

}  // namespace wscards
