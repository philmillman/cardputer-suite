#pragma once
// IMA ADPCM round trips, for hearing what the pool's ADPCM does to a sound (issue #6).
//
// - Beam 0: the board's own encoder and decoder, sistra/adpcm.h, so a render is what a
//   board would play.
// - Beam N: a look-ahead encoder tried on the host only. It's a trellis search that
//   keeps the N best ways of coding each block so far, each frame trying all 16 nibbles
//   from each, so a nibble that's a little worse now can win by leaving the step size
//   better placed for what follows. It starts from all 89 step indices. It gained about a
//   decibel on the demo for 35 times the work, so the board doesn't use it.
//
// roundTrip() encodes and decodes a sample, so the result is what a voice would read.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "sistra/adpcm.h"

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

// One block by trellis search, `beam` ways kept, written decoded into `out`.
inline void lookAhead(const int16_t* in, int n, int beam, int16_t* out) {
  struct Path {
    int predictor;
    int index;
    int64_t error;
    int parent;  // in the previous frame's kept paths, or the start index at frame 0
    int nibble;
  };
  // kept[i]: the paths kept after frame i.
  std::vector<std::vector<Path>> kept(static_cast<size_t>(n));
  for (int start = 0; start < 89; ++start) kept[0].push_back({in[0], start, 0, start, 0});
  std::vector<Path> next;
  std::vector<uint32_t> seen;
  for (int i = 1; i < n; ++i) {
    next.clear();
    const std::vector<Path>& from = kept[static_cast<size_t>(i - 1)];
    for (int k = 0; k < static_cast<int>(from.size()); ++k) {
      for (int nibble = 0; nibble < 16; ++nibble) {
        State st{from[static_cast<size_t>(k)].predictor, from[static_cast<size_t>(k)].index};
        const int64_t e = static_cast<int64_t>(decode(st, nibble)) - in[i];
        next.push_back({st.predictor, st.index, from[static_cast<size_t>(k)].error + e * e, k,
                        nibble});
      }
    }
    std::sort(next.begin(), next.end(),
              [](const Path& a, const Path& b) { return a.error < b.error; });
    // Two paths in the same state code the rest alike, so only the better one is kept.
    std::vector<Path>& keep = kept[static_cast<size_t>(i)];
    seen.clear();
    for (const Path& p : next) {
      const uint32_t key = static_cast<uint32_t>(p.predictor + 32768) << 7 |
                           static_cast<uint32_t>(p.index);
      if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
      seen.push_back(key);
      keep.push_back(p);
      if (static_cast<int>(keep.size()) == beam) break;
    }
  }
  // Back from the best path to the start, then decode its nibbles as a player would.
  std::vector<int> nibbles(static_cast<size_t>(n));
  int k = 0;
  for (int i = n - 1; i >= 1; --i) {
    const Path& p = kept[static_cast<size_t>(i)][static_cast<size_t>(k)];
    nibbles[static_cast<size_t>(i)] = p.nibble;
    k = p.parent;
  }
  State st{in[0], kept[0][static_cast<size_t>(k)].parent};
  out[0] = in[0];
  for (int i = 1; i < n; ++i) out[i] = decode(st, nibbles[static_cast<size_t>(i)]);
}

inline std::vector<int16_t> roundTrip(const int16_t* data, uint32_t frames, int beam = 0) {
  std::vector<int16_t> out(frames);
  uint8_t block[sistra::adpcm::kBlockBytes];
  int16_t decoded[sistra::adpcm::kBlockFrames];
  int index = 0;
  for (uint32_t at = 0; at < frames; at += kBlockFrames) {
    const int n = static_cast<int>(frames - at < kBlockFrames ? frames - at : kBlockFrames);
    if (beam > 0) {
      lookAhead(data + at, n, beam, out.data() + at);
      continue;
    }
    sistra::adpcm::encodeBlock(data + at, n, index, block);
    sistra::adpcm::decodeBlock(block, decoded);
    for (int i = 0; i < n; ++i) out[at + static_cast<uint32_t>(i)] = decoded[i];
  }
  return out;
}

}  // namespace ima_adpcm
