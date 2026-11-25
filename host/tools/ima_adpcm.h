#pragma once
// IMA ADPCM, 4 bits a frame, in 256-frame blocks, for hearing what it would do to Sistra's
// pool (issue #6). Each block starts with its first frame as is and a step index, as WAV's
// IMA ADPCM does, so playback can start at any block. The encoder tries every step index
// for each block's start and keeps the best, which a board's importer could do too.
//
// roundTrip() encodes and decodes a sample, so the result is what a voice would read.
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace ima_adpcm {

constexpr int kBlockFrames = 256;

constexpr int16_t kSteps[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int8_t kIndexStep[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

struct State {
  int predictor = 0;
  int index = 0;
};

// What the decoder does with one nibble.
inline int16_t decode(State& s, int nibble) {
  const int step = kSteps[s.index];
  int diff = step >> 3;
  if (nibble & 4) diff += step;
  if (nibble & 2) diff += step >> 1;
  if (nibble & 1) diff += step >> 2;
  s.predictor += (nibble & 8) ? -diff : diff;
  if (s.predictor > 32767) s.predictor = 32767;
  if (s.predictor < -32768) s.predictor = -32768;
  s.index += kIndexStep[nibble & 7];
  if (s.index < 0) s.index = 0;
  if (s.index > 88) s.index = 88;
  return static_cast<int16_t>(s.predictor);
}

// The standard encoder's choice of nibble for one frame.
inline int encode(const State& s, int sample) {
  const int step = kSteps[s.index];
  int delta = sample - s.predictor;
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

// One block from `start` index, written decoded into `out`. Returns the squared error.
inline int64_t block(const int16_t* in, int frames, int start, int16_t* out) {
  State s;
  s.predictor = in[0];
  s.index = start;
  out[0] = in[0];
  int64_t error = 0;
  for (int i = 1; i < frames; ++i) {
    out[i] = decode(s, encode(s, in[i]));
    const int64_t e = static_cast<int64_t>(out[i]) - in[i];
    error += e * e;
  }
  return error;
}

inline std::vector<int16_t> roundTrip(const int16_t* data, uint32_t frames) {
  std::vector<int16_t> out(frames);
  std::vector<int16_t> trial(kBlockFrames);
  for (uint32_t at = 0; at < frames; at += kBlockFrames) {
    const int n = static_cast<int>(frames - at < kBlockFrames ? frames - at : kBlockFrames);
    int best = 0;
    int64_t bestError = -1;
    for (int start = 0; start < 89; ++start) {
      const int64_t e = block(data + at, n, start, trial.data());
      if (bestError < 0 || e < bestError) {
        bestError = e;
        best = start;
      }
    }
    block(data + at, n, best, out.data() + at);
  }
  return out;
}

}  // namespace ima_adpcm
