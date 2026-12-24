#include "clack/samples.h"

#include <cmath>
#include <cstring>

#include "clack/audio.h"

namespace clack {
namespace {

constexpr uint32_t kHeaderBytes = 16;
constexpr uint16_t kVersion = 1;

struct Header {
  char magic[4];
  uint16_t version;
  uint16_t sounds;
  uint16_t takes;
  uint16_t zero;
  uint32_t bytes;
};
static_assert(sizeof(Header) == kHeaderBytes, "the file's layout");

}  // namespace

float speedForSemitones(float semitones) { return std::exp2f(semitones * (1.0f / 12.0f)); }

bool SampleBank::attach(const uint8_t* data, uint32_t size) {
  *this = SampleBank{};
  if (!data || size < kHeaderBytes || (reinterpret_cast<uintptr_t>(data) & 3) != 0) return false;
  Header h;
  std::memcpy(&h, data, sizeof(h));
  if (std::memcmp(h.magic, "CLAK", 4) != 0 || h.version != kVersion || h.bytes > size) return false;
  const uint32_t index = kHeaderBytes + h.sounds * sizeof(Sound) + h.takes * sizeof(Entry);
  if (h.sounds == 0 || index > h.bytes) return false;
  const Sound* sounds = reinterpret_cast<const Sound*>(data + kHeaderBytes);
  const Entry* entries = reinterpret_cast<const Entry*>(data + kHeaderBytes + h.sounds * sizeof(Sound));
  for (int i = 0; i < h.sounds; ++i) {
    const Sound& s = sounds[i];
    if (s.name[sizeof(s.name) - 1] != '\0' || s.presses == 0 || s.releases != s.presses ||
        s.first + s.presses + s.releases > h.takes) {
      return false;
    }
  }
  for (int i = 0; i < h.takes; ++i) {
    const Entry& e = entries[i];
    if ((e.offset & 1) != 0 || e.offset < index || e.offset > h.bytes || e.frames < 2 ||
        e.frames > (h.bytes - e.offset) / 2) {
      return false;
    }
  }
  data_ = data;
  sounds_ = sounds;
  entries_ = entries;
  count_ = h.sounds;
  return true;
}

const char* SampleBank::name(int sound) const {
  return sound >= 0 && sound < count_ ? sounds_[sound].name : "";
}

int SampleBank::takes(int sound) const {
  return sound >= 0 && sound < count_ ? sounds_[sound].presses : 0;
}

Take SampleBank::at(int index) const {
  const Entry& e = entries_[index];
  return {reinterpret_cast<const int16_t*>(data_ + e.offset), e.frames};
}

Take SampleBank::press(int sound, int take) const {
  if (take < 0 || take >= takes(sound)) return {};
  return at(sounds_[sound].first + take);
}

Take SampleBank::release(int sound, int take) const {
  if (take < 0 || take >= takes(sound)) return {};
  return at(sounds_[sound].first + sounds_[sound].presses + take);
}

}  // namespace clack
