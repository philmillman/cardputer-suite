#pragma once
#include <cstdint>

namespace clack {

// The codec runs at 32kHz, and the audio task makes 64 frames at a time (2ms).
constexpr int kSampleRate = 32000;
constexpr int kBlockFrames = 64;

constexpr int kLoops = 8;

// The pads are the keyboard's letters: q to p, a to l, then z to m.
constexpr int kPads = 26;
constexpr const char kPadKeys[kPads + 1] = "qwertyuiopasdfghjklzxcvbnm";
// The pad on a key, or -1.
constexpr int padForKey(char key) {
  for (int i = 0; i < kPads; ++i) {
    if (kPadKeys[i] == key) return i;
  }
  return -1;
}
// How far up the keyboard a pad is, 0 for z to 25 for p: the rows run low to high.
constexpr int padRank(int pad) { return pad >= 19 ? pad - 19 : (pad >= 10 ? pad - 3 : pad + 16); }
constexpr int padAtRank(int rank) {
  return rank < 7 ? rank + 19 : (rank < 16 ? rank + 3 : rank - 16);
}

// A small, fast random source. Each user keeps its own state, which must not be 0.
inline uint32_t nextRandom(uint32_t& state) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}
// 0 up to but not including 1.
inline float randomUnit(uint32_t& state) {
  return static_cast<float>(nextRandom(state) >> 8) * (1.0f / 16777216.0f);
}

// A pitch in semitones as a playback speed.
float speedForSemitones(float semitones);

}  // namespace clack
