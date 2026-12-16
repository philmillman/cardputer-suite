#pragma once
#include <cstdint>

#include "cards/eightmu.h"

namespace cards {

// What the 8mu page needs from the board. The hardware implementation is the watcher in
// firmware/main/cards; the tests use a fake.
class EightMuModel {
 public:
  struct Status {
    bool midi = false;   // a MIDI device is on the port
    bool seen = false;   // one has answered with an 8mu config
    uint32_t requests = 0;
    uint32_t generation = 0;  // goes up with each config reply
    eightmu::Config config;
    // The last USB CC or note seen for each control and button, for the monitor.
    uint8_t values[eightmu::kAnalogControls] = {};
    bool valuesSeen[eightmu::kAnalogControls] = {};
    bool buttonsPressed[eightmu::kButtons] = {};
  };

  enum class BackupState : uint8_t { Idle, Saving, Loading, Saved, Loaded, Failed };
  struct BackupStatus {
    BackupState state = BackupState::Idle;
    int done = 0;
    int total = eightmu::kBankCount;
    char message[40] = "";
    bool busy() const {
      return state == BackupState::Saving || state == BackupState::Loading;
    }
  };

  virtual ~EightMuModel() = default;

  virtual Status status() const = 0;
  // Asks the 8mu for its current config. False when no MIDI device is there.
  virtual bool reload() = 0;
  // Writes the current bank and the device options. False when no MIDI device is there.
  virtual bool write(const eightmu::Config& config) = 0;
  // A Program Change on channel 1, selecting bank 0 to 7.
  virtual bool selectBank(uint8_t bank) = 0;

  // Reads all eight banks, restoring the bank the 8mu was on, and writes them to the SD
  // card. loadAllBanks() reads the same file and writes each bank, checking it afterwards.
  virtual BackupStatus backupStatus() const = 0;
  virtual bool saveAllBanks() = 0;
  virtual bool loadAllBanks() = 0;
};

}  // namespace cards
