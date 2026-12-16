#include "eightmu.h"

#include <cstdio>
#include <cstring>
#include <sys/stat.h>

#include "cards/eightmu.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi/event.h"
#include "platform/sd_card.h"
#include "platform/usb_midi_host.h"

namespace wscards {
namespace {

constexpr const char* kBackupFolder = "/sd/8mu";
constexpr const char* kBackupPath = "/sd/8mu/backup.8mu";
constexpr const char* kBackupTemp = "/sd/8mu/backup.tmp";
constexpr char kBackupMagic[8] = {'8', 'M', 'U', 'C', 'F', 'G', '1', '\n'};
constexpr int kBackupHeader = 16;
constexpr uint32_t kBankWaitMs = 3000;
constexpr uint32_t kWriteSettleMs = 350;

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

}  // namespace

esp_err_t EightMu::begin() {
  platform::usbMidiHostSetSysexHandler(onSysex, this);
  return platform::usbMidiHostBegin(onMidi, this);
}

void EightMu::tick(uint32_t nowMs) {
  const platform::UsbHostStatus host = platform::usbMidiHostStatus();
  if (!host.midi) {
    midi_.store(false, std::memory_order_relaxed);
    seen_.store(false, std::memory_order_relaxed);
    lastRequestMs_.store(0, std::memory_order_relaxed);
    return;
  }

  midi_.store(true, std::memory_order_relaxed);
  if (seen_.load(std::memory_order_relaxed)) return;

  const uint32_t last = lastRequestMs_.load(std::memory_order_relaxed);
  if (last != 0 && nowMs - last < 1000) return;
  sendRequest(nowMs);
}

bool EightMu::sendRequest(uint32_t nowMs) {
  uint8_t request[8];
  const int length = cards::eightmu::request(request, sizeof(request));
  if (length <= 0 || !platform::usbMidiHostSendSysex(request, length)) return false;
  lastRequestMs_.store(nowMs, std::memory_order_relaxed);
  requests_.fetch_add(1, std::memory_order_relaxed);
  return true;
}

bool EightMu::reload() {
  if (!platform::usbMidiHostStatus().midi) return false;
  return sendRequest(nowMs());
}

bool EightMu::write(const cards::eightmu::Config& config) {
  if (!platform::usbMidiHostStatus().midi) return false;
  uint8_t message[cards::eightmu::kConfigLength];
  const int length = cards::eightmu::encode(config, message, sizeof(message));
  return length > 0 && platform::usbMidiHostSendSysex(message, length);
}

bool EightMu::selectBank(uint8_t bank) {
  if (!platform::usbMidiHostStatus().midi) return false;
  const midi::Event event{static_cast<uint8_t>(midi::kProgramChange), bank, 0};
  return platform::usbMidiHostSend(event);
}

EightMu::Status EightMu::status() const {
  Status out;
  out.midi = midi_.load(std::memory_order_relaxed);
  out.seen = seen_.load(std::memory_order_relaxed);
  out.requests = requests_.load(std::memory_order_relaxed);
  out.generation = generation_.load(std::memory_order_relaxed);
  if (out.seen) {
    std::lock_guard<std::mutex> lock(configMutex_);
    out.config = config_;
    std::memcpy(out.values, values_, sizeof(out.values));
    std::memcpy(out.valuesSeen, valuesSeen_, sizeof(out.valuesSeen));
    std::memcpy(out.buttonsPressed, buttonsPressed_, sizeof(out.buttonsPressed));
  }
  return out;
}

void EightMu::onSysex(const uint8_t* data, int length, void* context) {
  static_cast<EightMu*>(context)->handleSysex(data, length);
}

void EightMu::handleSysex(const uint8_t* data, int length) {
  cards::eightmu::Config config;
  if (!cards::eightmu::parse(data, length, config)) return;
  {
    std::lock_guard<std::mutex> lock(configMutex_);
    if (!seen_ || config_.bankIndex != config.bankIndex) {
      std::memset(values_, 0, sizeof(values_));
      std::memset(valuesSeen_, 0, sizeof(valuesSeen_));
      std::memset(buttonsPressed_, 0, sizeof(buttonsPressed_));
    }
    config_ = config;
  }
  generation_.fetch_add(1, std::memory_order_relaxed);
  seen_.store(true, std::memory_order_relaxed);
}

void EightMu::onMidi(const midi::Event& event, void* context) {
  static_cast<EightMu*>(context)->handleMidi(event);
}

void EightMu::handleMidi(const midi::Event& event) {
  std::lock_guard<std::mutex> lock(configMutex_);
  if (!seen_) return;

  if (event.type() == midi::kControlChange) {
    for (int i = 0; i < cards::eightmu::kAnalogControls; ++i) {
      const cards::eightmu::Control& c = config_.bank.usb[i];
      if (c.channel != 0 && event.channel() == c.channel - 1 && event.d1 == c.cc) {
        values_[i] = event.d2;
        valuesSeen_[i] = true;
      }
    }
    for (int i = 0; i < cards::eightmu::kButtons; ++i) {
      const cards::eightmu::Button& b = config_.bank.usbButtons[i];
      if (b.channel != 0 && b.mode == 1 && event.channel() == b.channel - 1 &&
          event.d1 == b.paramA) {
        buttonsPressed_[i] = event.d2 > 0;
      }
    }
    return;
  }

  const bool on = event.isNoteOn();
  const bool off = event.isNoteOff();
  if (!on && !off) return;
  for (int i = 0; i < cards::eightmu::kButtons; ++i) {
    const cards::eightmu::Button& b = config_.bank.usbButtons[i];
    if (b.channel != 0 && b.mode == 0 && event.channel() == b.channel - 1 &&
        event.d1 == b.paramA) {
      buttonsPressed_[i] = on;
    }
  }
}

void EightMu::statusText(char* out, int size) const {
  if (!out || size <= 0) return;
  out[0] = '\0';
  const Status s = status();
  if (!s.midi) return;

  if (!s.seen) {
    std::snprintf(out, size, "%s", s.requests > 3 ? "no 8mu reply" : "waiting for config");
    return;
  }

  const cards::eightmu::Config& c = s.config;
  if (cards::eightmu::support(c) == cards::eightmu::Support::NeedsFirmware15) {
    std::snprintf(out, size, "v1 %u.%u.%u needs 1.5+", c.major, c.minor, c.patch);
    return;
  }
  std::snprintf(out, size, "%s %u.%u.%u  bank %u", c.samd21 ? "v1" : "v2", c.major, c.minor,
                c.patch, static_cast<unsigned>(c.bankIndex) + 1);
}

// ---- All-bank backup and restore ----

EightMu::BackupStatus EightMu::backupStatus() const {
  std::lock_guard<std::mutex> lock(backupMutex_);
  return backup_;
}

void EightMu::setBackup(BackupState state, int done, const char* message) {
  std::lock_guard<std::mutex> lock(backupMutex_);
  backup_.state = state;
  backup_.done = done;
  backup_.total = cards::eightmu::kBankCount;
  std::snprintf(backup_.message, sizeof(backup_.message), "%s", message);
}

bool EightMu::saveAllBanks() { return startBackup(true); }
bool EightMu::loadAllBanks() { return startBackup(false); }

bool EightMu::startBackup(bool save) {
  if (backupBusy_.exchange(true)) return false;
  if (!platform::sdMounted()) {
    backupBusy_.store(false);
    setBackup(BackupState::Failed, 0, "No SD card");
    return false;
  }
  backupSaving_.store(save);
  setBackup(save ? BackupState::Saving : BackupState::Loading, 0,
             save ? "Saving all banks" : "Loading all banks");
  if (xTaskCreatePinnedToCore(backupTask, "8mu_backup", 4096, this, 5, nullptr, 0) != pdPASS) {
    backupBusy_.store(false);
    setBackup(BackupState::Failed, 0, "Can't start backup");
    return false;
  }
  return true;
}

void EightMu::backupTask(void* context) {
  EightMu* self = static_cast<EightMu*>(context);
  if (self->backupSaving_.load()) {
    self->runSave();
  } else {
    self->runLoad();
  }
  self->backupBusy_.store(false);
  vTaskDelete(nullptr);
}

bool EightMu::readBank(uint8_t bank, cards::eightmu::Config& out) {
  const Status before = status();
  if (!before.midi || !selectBank(bank)) return false;
  const uint32_t start = nowMs();
  bool requested = false;
  while (nowMs() - start < kBankWaitMs) {
    const Status s = status();
    if (s.seen && s.generation != before.generation && s.config.bankIndex == bank) {
      out = s.config;
      return true;
    }
    if (!requested && nowMs() - start >= 250) {
      reload();
      requested = true;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return false;
}

void EightMu::runSave() {
  const Status s = status();
  if (!s.midi || !s.seen) {
    setBackup(BackupState::Failed, 0, "No 8mu");
    return;
  }
  const uint8_t original = s.config.bankIndex;
  cards::eightmu::Config banks[cards::eightmu::kBankCount];
  for (int bank = 0; bank < cards::eightmu::kBankCount; ++bank) {
    char message[40];
    std::snprintf(message, sizeof(message), "Reading bank %d", bank + 1);
    setBackup(BackupState::Saving, bank, message);
    if (!readBank(static_cast<uint8_t>(bank), banks[bank])) {
      selectBank(original);
      std::snprintf(message, sizeof(message), "Bank %d didn't answer", bank + 1);
      setBackup(BackupState::Failed, bank, message);
      return;
    }
  }

  if (!writeBackup(banks)) {
    selectBank(original);
    setBackup(BackupState::Failed, cards::eightmu::kBankCount, "Can't write the SD card");
    return;
  }

  cards::eightmu::Config restored;
  readBank(original, restored);
  setBackup(BackupState::Saved, cards::eightmu::kBankCount, "Saved 8 banks");
}

void EightMu::runLoad() {
  const Status s = status();
  if (!s.midi || !s.seen) {
    setBackup(BackupState::Failed, 0, "No 8mu");
    return;
  }
  cards::eightmu::Config banks[cards::eightmu::kBankCount];
  if (!readBackup(banks)) {
    setBackup(BackupState::Failed, 0, "No backup on the SD card");
    return;
  }

  const uint8_t original = s.config.bankIndex;
  for (int bank = 0; bank < cards::eightmu::kBankCount; ++bank) {
    banks[bank].samd21 = s.config.samd21;
    banks[bank].bankIndex = static_cast<uint8_t>(bank);
    char message[40];
    std::snprintf(message, sizeof(message), "Writing bank %d", bank + 1);
    setBackup(BackupState::Loading, bank, message);

    cards::eightmu::Config current;
    if (!readBank(static_cast<uint8_t>(bank), current) || !write(banks[bank])) {
      selectBank(original);
      std::snprintf(message, sizeof(message), "Bank %d failed", bank + 1);
      setBackup(BackupState::Failed, bank, message);
      return;
    }
    vTaskDelay(pdMS_TO_TICKS(kWriteSettleMs));
    if (!readBank(static_cast<uint8_t>(bank), current) ||
        !cards::eightmu::sameSettings(current, banks[bank])) {
      selectBank(original);
      std::snprintf(message, sizeof(message), "Bank %d didn't match", bank + 1);
      setBackup(BackupState::Failed, bank, message);
      return;
    }
  }

  cards::eightmu::Config restored;
  readBank(original, restored);
  setBackup(BackupState::Loaded, cards::eightmu::kBankCount, "Loaded 8 banks");
}

bool EightMu::writeBackup(const cards::eightmu::Config banks[cards::eightmu::kBankCount]) {
  ::mkdir(kBackupFolder, 0777);
  std::FILE* file = std::fopen(kBackupTemp, "wb");
  if (!file) return false;

  uint8_t header[kBackupHeader] = {};
  std::memcpy(header, kBackupMagic, sizeof(kBackupMagic));
  header[8] = cards::eightmu::kBankCount;
  bool ok = std::fwrite(header, 1, sizeof(header), file) == sizeof(header);
  for (int bank = 0; ok && bank < cards::eightmu::kBankCount; ++bank) {
    uint8_t message[cards::eightmu::kConfigLength];
    const int length = cards::eightmu::encode(banks[bank], message, sizeof(message));
    ok = length == cards::eightmu::kConfigLength &&
         std::fwrite(message, 1, static_cast<size_t>(length), file) ==
             static_cast<size_t>(length);
  }
  if (std::fclose(file) != 0) ok = false;
  if (!ok) {
    std::remove(kBackupTemp);
    return false;
  }
  std::remove(kBackupPath);
  if (std::rename(kBackupTemp, kBackupPath) != 0) {
    std::remove(kBackupTemp);
    return false;
  }
  return true;
}

bool EightMu::readBackup(cards::eightmu::Config banks[cards::eightmu::kBankCount]) {
  std::FILE* file = std::fopen(kBackupPath, "rb");
  if (!file) return false;

  uint8_t header[kBackupHeader] = {};
  bool ok = std::fread(header, 1, sizeof(header), file) == sizeof(header) &&
            std::memcmp(header, kBackupMagic, sizeof(kBackupMagic)) == 0 &&
            header[8] == cards::eightmu::kBankCount;
  for (int bank = 0; ok && bank < cards::eightmu::kBankCount; ++bank) {
    uint8_t message[cards::eightmu::kConfigLength];
    ok = std::fread(message, 1, sizeof(message), file) == sizeof(message) &&
         cards::eightmu::parseUpdate(message, sizeof(message), banks[bank]);
    if (ok) banks[bank].bankIndex = static_cast<uint8_t>(bank);
  }
  std::fclose(file);
  return ok;
}

}  // namespace wscards
