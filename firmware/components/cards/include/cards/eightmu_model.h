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
  };

  virtual ~EightMuModel() = default;

  virtual Status status() const = 0;
  // Asks the 8mu for its current config. False when no MIDI device is there.
  virtual bool reload() = 0;
  // Writes the current bank and the device options. False when no MIDI device is there.
  virtual bool write(const eightmu::Config& config) = 0;
  // A Program Change on channel 1, selecting bank 0 to 7.
  virtual bool selectBank(uint8_t bank) = 0;
};

}  // namespace cards
