#pragma once
#include <cstdint>
#include <cstdio>

#include "cards/eightmu_model.h"

// Stands in for the 8mu watcher in the desktop renderer and UI tests. A reload, bank
// change or write behaves like a working 8mu unless the matching flag says otherwise.
class FakeEightMu : public cards::EightMuModel {
 public:
  Status status() const override { return st; }

  bool reload() override {
    if (!st.midi) return false;
    ++reloads;
    if (reloadWorks) ++st.generation;
    return reloadWorks;
  }

  bool selectBank(uint8_t bank) override {
    if (!st.midi) return false;
    ++bankChanges;
    lastBank = bank;
    if (bankWorks) {
      st.config.bankIndex = bank;
      ++st.generation;
    }
    return bankWorks;
  }

  bool write(const cards::eightmu::Config& config) override {
    if (!st.midi) return false;
    ++writes;
    lastWritten = config;
    if (writeWorks) {
      st.config = config;
      ++st.generation;
    }
    return writeWorks;
  }

  BackupStatus backupStatus() const override { return backup; }
  bool saveAllBanks() override {
    if (!st.midi) return false;
    ++saves;
    backup.state = backupWorks ? BackupState::Saved : BackupState::Failed;
    backup.done = backup.total;
    std::snprintf(backup.message, sizeof(backup.message), "%s",
                  backupWorks ? "Saved 8 banks" : "Save failed");
    return backupWorks;
  }
  bool loadAllBanks() override {
    if (!st.midi) return false;
    ++loads;
    backup.state = backupWorks ? BackupState::Loaded : BackupState::Failed;
    backup.done = backup.total;
    std::snprintf(backup.message, sizeof(backup.message), "%s",
                  backupWorks ? "Loaded 8 banks" : "Load failed");
    return backupWorks;
  }

  void setConfig(const cards::eightmu::Config& config) {
    st.midi = true;
    st.seen = true;
    st.config = config;
    ++st.generation;
  }

  Status st;
  BackupStatus backup;
  bool reloadWorks = true;
  bool bankWorks = true;
  bool writeWorks = true;
  bool backupWorks = true;
  int reloads = 0;
  int bankChanges = 0;
  int writes = 0;
  int saves = 0;
  int loads = 0;
  uint8_t lastBank = 0;
  cards::eightmu::Config lastWritten;
};
