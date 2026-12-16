#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>

#include "cards/eightmu_model.h"
#include "esp_err.h"
#include "midi/event.h"

namespace wscards {

// Watches the USB port for an 8mu and asks for its current configuration. The protocol is
// in cards/eightmu; this keeps the hardware side on its own task while the screens read
// the result.
class EightMu : public cards::EightMuModel {
 public:
  // Starts the USB MIDI host and its SysEx handler. Safe after usbPicobootBegin(): both
  // drivers share the installed USB host and have their own clients.
  esp_err_t begin();

  // Call from the UI loop. Asks again once a second until the 8mu replies.
  void tick(uint32_t nowMs);

  Status status() const override;
  bool reload() override;
  bool write(const cards::eightmu::Config& config) override;
  bool selectBank(uint8_t bank) override;
  BackupStatus backupStatus() const override;
  bool saveAllBanks() override;
  bool loadAllBanks() override;

  // A short line for the System page, e.g. "v1 1.5.2 bank 1". Empty when no MIDI device
  // is on the port, so the row can stay out of the page.
  void statusText(char* out, int size) const;

 private:
  static void onSysex(const uint8_t* data, int length, void* context);
  static void onMidi(const midi::Event& event, void* context);
  static void backupTask(void* context);
  void handleSysex(const uint8_t* data, int length);
  void handleMidi(const midi::Event& event);
  bool sendRequest(uint32_t nowMs);
  bool startBackup(bool save);
  bool readBank(uint8_t bank, cards::eightmu::Config& out);
  void runSave();
  void runLoad();
  bool writeBackup(const cards::eightmu::Config banks[cards::eightmu::kBankCount]);
  bool readBackup(cards::eightmu::Config banks[cards::eightmu::kBankCount]);
  void setBackup(BackupState state, int done, const char* message);

  mutable std::mutex configMutex_;
  cards::eightmu::Config config_;
  uint8_t values_[cards::eightmu::kAnalogControls] = {};
  bool valuesSeen_[cards::eightmu::kAnalogControls] = {};
  bool buttonsPressed_[cards::eightmu::kButtons] = {};
  std::atomic<bool> midi_{false};
  std::atomic<bool> seen_{false};
  std::atomic<uint32_t> generation_{0};
  std::atomic<uint32_t> lastRequestMs_{0};
  std::atomic<uint32_t> requests_{0};
  std::atomic<bool> backupBusy_{false};
  std::atomic<bool> backupSaving_{false};
  mutable std::mutex backupMutex_;
  BackupStatus backup_;
};

}  // namespace wscards
