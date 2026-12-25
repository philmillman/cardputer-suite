#pragma once
#include <cstdint>

namespace clack {

// One recording of one press or release: 16-bit mono at 32kHz.
struct Take {
  const int16_t* data = nullptr;
  uint32_t frames = 0;
};

// The built-in sounds, read where they are: in flash on the board, in a file's bytes on a
// desktop. host/tools/make_clack_samples.py makes the file and describes it.
//
// Each sound is several takes of a button's press and as many of its release, so the same
// key never sounds quite the same twice.
class SampleBank {
 public:
  // Checks the whole index before using any of it. `data` must stay, and be 4-byte aligned.
  bool attach(const uint8_t* data, uint32_t size);
  bool ready() const { return sounds_ != nullptr; }

  int count() const { return count_; }
  // As the pack names it: "halo-space".
  const char* name(int sound) const;
  // How many presses a sound has, and how many releases.
  int takes(int sound) const;
  Take press(int sound, int take) const;
  Take release(int sound, int take) const;

 private:
  struct Sound {
    char name[18];
    uint16_t first;
    uint8_t presses;
    uint8_t releases;
    uint16_t zero;
  };
  struct Entry {
    uint32_t offset;
    uint32_t frames;
  };
  static_assert(sizeof(Sound) == 24 && sizeof(Entry) == 8, "the file's layout");

  Take at(int index) const;

  const uint8_t* data_ = nullptr;
  const Sound* sounds_ = nullptr;
  const Entry* entries_ = nullptr;
  int count_ = 0;
};

}  // namespace clack
