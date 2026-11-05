#pragma once
#include <cstdint>

#include "midi/event.h"
#include "synth/synth.h"

namespace synth {

enum class PickupMode : uint8_t { Auto, Mono, Poly };

struct GuitarConfig {
  PickupMode mode = PickupMode::Auto;
  uint8_t baseChannel = 0;  // the channel for string 0 in mono mode
  bool reverseStrings = false;
  // Fishman's default isn't confirmed, so this is a setting. An RPN 0 message
  // from the sender overrides it per channel.
  float bendRangeSemis = 12.0f;
  uint8_t velocityGate = 0;  // note-ons at or below this are ignored
  // Notes are held back this long and dropped if they end or are replaced first.
  // This rejects tracking glitches but adds latency, so it is off by default.
  uint16_t holdoffMs = 0;
};

// What the MIDI monitor screen shows.
struct InputMonitor {
  uint32_t noteOns[16] = {};
  uint8_t lastNote[16] = {};
  int16_t lastBend[16] = {};
  uint32_t rejected = 0;
  bool monoDetected = false;
};

// Turns TriplePlay MIDI into Synth calls. In mono mode each channel is a string
// with its own voice and pitch bend. In poly mode all notes share one channel.
class GuitarInput {
 public:
  explicit GuitarInput(Synth& synth) : synth_(synth) {}

  void configure(const GuitarConfig& config);
  void handle(const midi::Event& e);
  // Call once per audio block. Releases held-back notes whose time is up.
  void advance(float milliseconds);
  bool monoActive() const;
  const InputMonitor& monitor() const { return monitor_; }

 private:
  struct Pending {
    bool used = false;
    uint8_t channel = 0;
    uint8_t note = 0;
    uint8_t velocity = 0;
    float ageMs = 0.0f;
  };
  static constexpr float kAutoWindowMs = 10000.0f;
  static constexpr float kNeverSeen = -1.0f;

  void onNoteOn(const midi::Event& e);
  void onNoteOff(const midi::Event& e);
  void onCc(const midi::Event& e);
  void onBend(const midi::Event& e);
  void play(uint8_t channel, uint8_t note, uint8_t velocity);
  int stringFor(uint8_t channel) const;

  Synth& synth_;
  GuitarConfig config_;
  InputMonitor monitor_;
  Pending pending_[kVoices];
  float nowMs_ = 0.0f;
  float lastSeenMs_[16];
  float bendRange_[16];
  int lastBend_[16] = {};
  uint8_t rpnMsb_[16];
  uint8_t rpnLsb_[16];
};

}  // namespace synth
