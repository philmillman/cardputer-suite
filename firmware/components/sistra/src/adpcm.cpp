#include "sistra/adpcm.h"

#include <cstring>

#include "sistra/voice.h"

namespace sistra::adpcm {
namespace {

constexpr int16_t kSteps[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int8_t kIndexStep[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

// The decoder's work for each step index and nibble magnitude, worked out once: how far
// the predictor moves, and the next step index. It's what IMA's shifts and adds give, so
// the sound is exactly the standard decoder's, for about a third of the work a frame.
struct Tables {
  int16_t diff[89 * 8];
  uint8_t next[89 * 8];
};

constexpr Tables makeTables() {
  Tables t{};
  for (int index = 0; index < 89; ++index) {
    const int step = kSteps[index];
    for (int n = 0; n < 8; ++n) {
      int diff = step >> 3;
      if (n & 4) diff += step;
      if (n & 2) diff += step >> 1;
      if (n & 1) diff += step >> 2;
      int next = index + kIndexStep[n];
      next = next < 0 ? 0 : next > 88 ? 88 : next;
      t.diff[index * 8 + n] = static_cast<int16_t>(diff);
      t.next[index * 8 + n] = static_cast<uint8_t>(next);
    }
  }
  return t;
}

constexpr Tables kTables = makeTables();

// What the decoder does with one nibble.
inline int decodeNibble(int& predictor, int& index, int nibble) {
  const int at = index * 8 + (nibble & 7);
  const int diff = kTables.diff[at];
  predictor += (nibble & 8) ? -diff : diff;
  predictor = predictor > 32767 ? 32767 : predictor < -32768 ? -32768 : predictor;
  index = kTables.next[at];
  return predictor;
}

// The nibble that comes closest to `sample` from here.
inline int nearestNibble(int predictor, int index, int sample) {
  const int step = kSteps[index];
  int delta = sample - predictor;
  int nibble = 0;
  if (delta < 0) {
    nibble = 8;
    delta = -delta;
  }
  if (delta >= step) {
    nibble |= 4;
    delta -= step;
  }
  if (delta >= step >> 1) {
    nibble |= 2;
    delta -= step >> 1;
  }
  if (delta >= step >> 2) nibble |= 1;
  return nibble;
}

// Codes frames 1..n-1 from `start`, into `out`'s nibbles when given. Returns the squared
// error, and the index it ended on in `end`.
int64_t code(const int16_t* in, int n, int start, uint8_t* out, int& end) {
  int predictor = in[0];
  int index = start;
  int64_t error = 0;
  for (int i = 1; i < n; ++i) {
    const int nibble = nearestNibble(predictor, index, in[i]);
    const int64_t e = static_cast<int64_t>(decodeNibble(predictor, index, nibble)) - in[i];
    error += e * e;
    if (out) {
      uint8_t& b = out[kHeaderBytes + (i - 1) / 2];
      b = (i - 1) % 2 ? static_cast<uint8_t>(b | nibble << 4) : static_cast<uint8_t>(nibble);
    }
  }
  end = index;
  return error;
}

}  // namespace

void encodeBlock(const int16_t* in, int n, int& index, uint8_t* out, int search) {
  int best = index;
  int64_t bestError = -1;
  int end = 0;
  const int from = index - search < 0 ? 0 : index - search;
  const int to = index + search > 88 ? 88 : index + search;
  for (int start = from; start <= to; ++start) {
    const int64_t e = code(in, n, start, nullptr, end);
    if (bestError < 0 || e < bestError) {
      bestError = e;
      best = start;
    }
  }
  std::memset(out, 0, kBlockBytes);
  const uint16_t first = static_cast<uint16_t>(in[0]);
  out[0] = static_cast<uint8_t>(first);
  out[1] = static_cast<uint8_t>(first >> 8);
  out[2] = static_cast<uint8_t>(best);
  code(in, n, best, out, end);
  index = end;
}

Decoder startBlock(const uint8_t* block) {
  return Decoder{firstFrame(block), block[2] > 88 ? 88 : block[2]};
}

void decodeRange(const uint8_t* block, int from, int to, Decoder& d, int16_t* out) {
  const uint8_t* nibbles = block + kHeaderBytes;
  int predictor = d.predictor;
  int index = d.index;
  int i = from;
  // Frame i's nibble is the low half of byte (i - 1) / 2 for odd i, the high half for even.
  if (i < to && i % 2 == 0) {
    out[i] = static_cast<int16_t>(decodeNibble(predictor, index, nibbles[(i - 1) / 2] >> 4));
    ++i;
  }
  for (; i + 1 < to; i += 2) {
    const uint8_t b = nibbles[(i - 1) / 2];
    out[i] = static_cast<int16_t>(decodeNibble(predictor, index, b & 15));
    out[i + 1] = static_cast<int16_t>(decodeNibble(predictor, index, b >> 4));
  }
  if (i < to) out[i] = static_cast<int16_t>(decodeNibble(predictor, index, nibbles[(i - 1) / 2] & 15));
  d.predictor = predictor;
  d.index = index;
}

void decodeBlock(const uint8_t* block, int16_t* out) {
  Decoder d = startBlock(block);
  out[0] = static_cast<int16_t>(d.predictor);
  decodeRange(block, 1, kBlockFrames, d, out);
}

}  // namespace sistra::adpcm

namespace sistra {

void readFrames(const SampleRef& sample, uint32_t from, uint32_t count, int16_t* out) {
  if (sample.data) {
    std::memcpy(out, sample.data + from, count * sizeof(int16_t));
    return;
  }
  if (!sample.blocks) return;
  int16_t block[adpcm::kBlockFrames];
  while (count > 0) {
    const uint32_t b = from / adpcm::kBlockFrames;
    const uint32_t at = from % adpcm::kBlockFrames;
    uint32_t n = adpcm::kBlockFrames - at;
    if (n > count) n = count;
    adpcm::decodeBlock(sample.blocks + b * adpcm::kBlockBytes, block);
    std::memcpy(out, block + at, n * sizeof(int16_t));
    out += n;
    from += n;
    count -= n;
  }
}

int16_t FrameReader::at(uint32_t frame) {
  if (sample_.data) return sample_.data[frame];
  if (frame - from_ >= static_cast<uint32_t>(adpcm::kBlockFrames)) {
    const uint32_t b = frame / adpcm::kBlockFrames;
    from_ = b * adpcm::kBlockFrames;
    adpcm::decodeBlock(sample_.blocks + b * adpcm::kBlockBytes, block_);
  }
  return block_[frame - from_];
}

}  // namespace sistra
