#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "midi/event.h"
#include "seq/project.h"
#include "seq/sequencer.h"
#include "ui/device_map.h"
#include "ui/seq_mode.h"

namespace ui {

class DeviceStore;

// LFO mode: 16 slots, each sending an LFO or an envelope to one CC on external gear. It
// reuses the sequencer's modulators on a project with no steps: slot n is mods[n % 4] of
// track n / 4, with its own channel.
constexpr int kLfoSlots = 16;
constexpr int kLfoHistory = 120;  // scope samples per slot

struct LfoSettings {
  uint8_t inputChannel = 0xFF;  // the channel whose notes fire envelopes; 0xFF is any
  bool sendClock = false;       // send MIDI clock and Start/Stop with the internal tempo
  uint8_t slotProfile[kLfoSlots] = {};  // the profile whose CC names a slot shows
};

// Slots on a device profile check each CC against the device's chart: one that's an Action
// there (save, erase, factory reset...) is blocked, and never sent.

class LfoMode : public SdProjectOwner {
 public:
  // The sequencer task's lock, through the backend, as for SeqMode.
  class Lock {
   public:
    explicit Lock(LfoMode& mode) : backend_(mode.backend_) { backend_.lock(); }
    ~Lock() { backend_.unlock(); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

   private:
    SeqBackend& backend_;
  };

  LfoMode(seq::Project& project, seq::Sequencer& sequencer, SeqBackend& backend);

  SeqBackend& backend() override { return backend_; }
  seq::Project& project() { return project_; }
  seq::Sequencer& sequencer() { return sequencer_; }

  // Where device charts come from. Without one, device profiles have no names or blocks.
  void setDeviceStore(DeviceStore* store) { store_ = store; }
  DeviceStore* deviceStore() { return store_; }

  // Loads the working copy, or sets up empty slots, and starts the internal clock. Call it
  // after decodeSettings(). As when opening a project, no blocked CC is sent.
  void begin();

  // ---- Slots
  int slot() const { return slot_; }
  void setSlot(int slot);
  seq::CcMod& mod(int slot);
  const seq::CcMod& mod(int slot) const;
  // The CC value the slot last sent, or -1.
  int value(int slot) const;
  int profile(int slot) const { return settings_.slotProfile[slot]; }
  // Also moves the slot to the profile's channel, if it has one and `takeChannel`.
  void setProfile(int slot, int profile, bool takeChannel = true);
  // Sets the slot's CC, and checks it against the slot's device.
  void setCc(int slot, uint8_t cc);
  // The chart behind a profile, read from the store and kept until another is needed, or
  // nullptr for a profile that isn't a device or a chart that can't be read.
  const DeviceMap* deviceMap(int profile);
  // The chart entry for the slot's CC, or nullptr.
  const DeviceCc* deviceCc(int slot);
  // True when the slot's CC is an Action on its device, so nothing is sent.
  bool blocked(int slot) const { return blocked_[slot]; }
  // Checks a slot's CC against its device again, and learns its name. Call after changing
  // a slot's CC or profile directly.
  void refreshSlot(int slot);
  void refreshSlots();
  void resetSlots();
  // Turns a slot off, or back on as what it was. One with nothing remembered, as after a
  // restart, comes on as an LFO.
  void toggleSlot(int slot);
  // Back to an empty slot: off, with its own CC, on channel 1 and no device.
  void clearSlot(int slot);
  // While any slot is soloed, only soloed slots send.
  void toggleSolo(int slot);
  bool anySolo() const;
  void edited() { dirty_ = true; }

  // ---- Transport
  void togglePlay();
  bool playing() const { return sequencer_.playing(); }
  void tap();
  void setBpm(int hundredths);
  void setExternalClock(bool external);

  // ---- Settings
  const LfoSettings& settings() const { return settings_; }
  void setInputChannel(uint8_t channel);
  void setSendClock(bool on);
  // For the output: false for clock and Start/Stop that shouldn't go out.
  bool shouldSend(const midi::Event& e) const;

  // ---- MIDI in. Call with the lock held, from the sequencer task.
  void input(const midi::Event& e);

  // ---- Scope. Call once a frame; it records every slot's value.
  void sample();
  // The value `age` samples ago, from 0, or -1 when there's none.
  int history(int slot, int age) const;

  // ---- Saving. The slots save in file slot 0, in the format of a project on the SD card; the
  // settings separately, and those are the ones begin() uses.
  bool takeDirty();
  bool takeSettingsDirty();
  bool saveWorking();
  // Projects on the SD card: the slots and their devices, the tempo and clock, and which
  // notes fire envelopes. Opening one never sends a CC its devices' charts block: nothing
  // goes out until the charts are read, and a slot that was blocked when it was saved turns
  // Off when its device isn't on this card. Other slots whose device isn't keep working, on
  // MIDI out.
  bool saveSd(const char* name) override;
  bool loadSd(const char* name) override;
  const char* sdName() const override { return sdName_; }
  // How many slots' devices weren't found.
  bool openedNote(char* out, int size) const override;
  // Each slot's profile is saved as a hash of its name, so adding a file doesn't move it.
  static constexpr int kSettingsBlobSize = 5 + 2 * kLfoSlots;
  int encodeSettings(uint8_t* out, int size) const;
  bool decodeSettings(const uint8_t* data, int size);

 private:
  void apply();
  void defaults();
  void forgetSources();
  void encodeRig(std::vector<uint8_t>& out);
  bool decodeSd(const std::vector<uint8_t>& bytes);

  seq::Project& project_;
  seq::Sequencer& sequencer_;
  SeqBackend& backend_;
  DeviceStore* store_ = nullptr;
  std::unique_ptr<DeviceMap> map_;
  int mapDevice_ = -1;
  bool blocked_[kLfoSlots] = {};
  // A bit for each slot that was blocked when it was saved. While its device isn't found, as
  // with no SD card in, it stays blocked. Choosing a device or CC
  // clears it.
  uint16_t keepBlocked_ = 0;
  uint16_t missingSlots_ = 0;  // slots whose device decodeSettings() didn't find
  LfoSettings settings_;
  int slot_ = 0;
  seq::ModSource lastSource_[kLfoSlots];  // what a slot that's off goes back to
  bool dirty_ = false;
  bool settingsDirty_ = false;
  uint8_t history_[kLfoSlots][kLfoHistory];
  int historyHead_ = 0;
  int historyCount_ = 0;
  char sdName_[kSdNameLength + 1] = "";
  int missingDevices_ = 0;  // in the project last opened
};

// Lengths in ticks as music: "1/16", "1/8T", "2 bars", "0".
void formatTicks(int ticks, char* out, int size);
// The LFO periods and envelope times the UI steps through.
int nextLfoPeriod(int ticks, int direction);
int nextEnvTime(int ticks, int direction);

}  // namespace ui
