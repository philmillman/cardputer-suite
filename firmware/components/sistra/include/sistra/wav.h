#pragma once
#include <cstdint>

namespace sistra {

// Somewhere to read a file's bytes from: a file on the SD card, or memory in the tests.
class ByteSource {
 public:
  virtual ~ByteSource() = default;
  virtual uint32_t size() const = 0;
  virtual bool read(uint32_t offset, void* out, uint32_t length) = 0;
};

struct WavInfo {
  uint16_t format = 0;  // 1 integer PCM, 3 float
  uint16_t channels = 0;
  uint16_t bits = 0;
  uint32_t rate = 0;
  uint32_t dataOffset = 0;
  uint32_t dataBytes = 0;
  uint32_t frames = 0;
  int bytesPerFrame() const { return channels * (bits / 8); }
};

enum class WavError : uint8_t { None, NotWav, Unsupported, NoData };
const char* wavErrorText(WavError error);

// Finds the format and the sound in a WAV file, whatever order its chunks come in.
// Integer PCM at 8, 16, 24 or 32 bits and 32-bit float, any number of channels, any rate
// from 4kHz to 192kHz. A data chunk that claims more than the file holds is cut short.
WavError parseWav(ByteSource& in, WavInfo& out);

// Turns a WAV's frames into the pool's 16-bit mono at 32kHz or 16kHz: channels are
// averaged, and the rate converted, low-passed first when going down so nothing aliases.
// Feed it whole frames in order.
class WavConverter {
 public:
  void begin(const WavInfo& info, uint32_t targetRate);
  // At most this many frames come out in all.
  uint32_t outputFrames() const { return outputFrames_; }
  // How many frames `inputFrames` frames can make at most, to size `out`.
  int maxOutput(int inputFrames) const;
  // Returns how many frames it wrote to `out`.
  int process(const uint8_t* bytes, int frames, int16_t* out, int capacity);
  // After the last frame: the one output frame still owed, if any. Returns 0 or 1.
  int finish(int16_t* out);

 private:
  struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;
    float run(float x) {
      const float y = b0 * x + z1;
      z1 = b1 * x - a1 * y + z2;
      z2 = b2 * x - a2 * y;
      return y;
    }
  };
  float decode(const uint8_t* frame) const;

  WavInfo info_;
  uint32_t outputFrames_ = 0;
  uint64_t step_ = 0;   // source frames per output frame, 32.32
  uint64_t phase_ = 0;  // between prev_ and the next source frame, 32.32
  uint32_t made_ = 0;   // frames out so far
  float prev_ = 0.0f;
  bool started_ = false;
  bool filter_ = false;
  Biquad lowpass_[2];
};

// A 44-byte header for 16-bit mono, as recordings are written.
void writeWavHeader(uint8_t* out, uint32_t rate, uint32_t frames);
constexpr int kWavHeaderBytes = 44;

}  // namespace sistra
