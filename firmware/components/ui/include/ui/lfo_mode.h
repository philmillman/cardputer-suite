#pragma once
#include <cstdint>

#include "midi/event.h"
#include "seq/project.h"
#include "seq/sequencer.h"
#include "ui/seq_mode.h"

namespace ui {

// LFO mode: 16 slots, each sending an LFO or an envelope to one CC on external gear. It
// reuses the sequencer's modulators on a project with no steps: slot n is mods[n % 4] of
// track n / 4, with its own channel.
constexpr int kLfoSlots = 16;
constexpr int kLfoHistory = 120;  // scope samples per slot

struct LfoSettings {
  uint8_t inputChannel = 0xFF;  // the channel whose notes fire envelopes; 0xFF is any
  bool sendClock = false;       // send MIDI clock and Start/Stop with the internal tempo
  bool fastOutput = false;      // twice the CC rate, for USB without DIN
  uint8_t slotProfile[kLfoSlots] = {};  // the profile whose CC names a slot shows
};

class LfoMode {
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

  SeqBackend& backend() { return backend_; }
  seq::Project& project() { return project_; }
  seq::Sequencer& sequencer() { return sequencer_; }

  // Loads the working copy, or sets up empty slots, and starts the internal clock.
  void begin();

  // ---- Slots
  int slot() const { return slot_; }
  void setSlot(int slot);
  seq::CcMod& mod(int slot);
  const seq::CcMod& mod(int slot) const;
  // The CC value the slot last sent, or -1.
  int value(int slot) const;
  int profile(int slot) const { return settings_.slotProfile[slot]; }
  // Also moves the slot to the profile's channel, if it has one.
  void setProfile(int slot, int profile);
  void resetSlots();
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
  void setFastOutput(bool on);
  // For the output: false for clock and Start/Stop that shouldn't go out.
  bool shouldSend(const midi::Event& e) const;

  // ---- MIDI in. Call with the lock held, from the sequencer task.
  void input(const midi::Event& e);

  // ---- Scope. Call once a frame; it records every slot's value.
  void sample();
  // The value `age` samples ago, from 0, or -1 when there's none.
  int history(int slot, int age) const;

  // ---- Saving. The slots save as a project in file slot 0; the settings separately.
  bool takeDirty();
  bool takeSettingsDirty();
  bool saveWorking();
  static constexpr int kSettingsBlobSize = 5 + kLfoSlots;
  int encodeSettings(uint8_t* out, int size) const;
  bool decodeSettings(const uint8_t* data, int size);

 private:
  void apply();
  void defaults();

  seq::Project& project_;
  seq::Sequencer& sequencer_;
  SeqBackend& backend_;
  LfoSettings settings_;
  int slot_ = 0;
  bool dirty_ = false;
  bool settingsDirty_ = false;
  uint8_t history_[kLfoSlots][kLfoHistory];
  int historyHead_ = 0;
  int historyCount_ = 0;
};

// Lengths in ticks as music: "1/16", "1/8T", "2 bars", "0".
void formatTicks(int ticks, char* out, int size);
// The LFO periods and envelope times the UI steps through.
int nextLfoPeriod(int ticks, int direction);
int nextEnvTime(int ticks, int direction);

}  // namespace ui
