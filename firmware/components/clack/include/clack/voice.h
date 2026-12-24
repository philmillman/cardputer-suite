#pragma once
#include <cstdint>

#include "clack/audio.h"
#include "clack/samples.h"

namespace clack {

// One take playing once, at some speed and level, into a loop's bus.
class Voice {
 public:
  // Starts `offset` frames into the next block.
  void start(const Take& take, float speed, float gain, int bus, int offset, uint32_t order);
  // Fades out over a block, so it can stop without a click.
  void fade();
  void kill() { active_ = false; }
  bool active() const { return active_; }
  int bus() const { return bus_; }
  uint32_t order() const { return order_; }
  // Adds the next block to `out`.
  void render(float* out);

 private:
  const int16_t* data_ = nullptr;
  uint32_t position_ = 0;  // in 1/65536 frames
  uint32_t end_ = 0;
  uint32_t step_ = 0;
  float gain_ = 0.0f;
  uint32_t order_ = 0;
  int16_t offset_ = 0;
  uint8_t bus_ = 0;
  bool active_ = false;
  bool fading_ = false;
};

}  // namespace clack
