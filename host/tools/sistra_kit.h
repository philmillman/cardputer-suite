#pragma once
// A small kit made in code, for Sistra Cardputer's desktop renders, benchmark and screens:
// drums, a held pad and a bell, put in a pool the way samples from the SD card would be.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "sistra/audio.h"
#include "sistra/pool.h"

namespace sistra_kit {

constexpr float kSr = static_cast<float>(sistra::kSampleRate);
constexpr float kTwoPi = 6.2831853f;

struct Noise {
  uint32_t state = 0x12345678u;
  float next() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(static_cast<int32_t>(state)) * (1.0f / 2147483648.0f);
  }
};

inline std::vector<int16_t> toPcm(const std::vector<float>& v) {
  std::vector<int16_t> out(v.size());
  for (size_t i = 0; i < v.size(); ++i) {
    float x = v[i];
    x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    out[i] = static_cast<int16_t>(std::lrintf(x * 32000.0f));
  }
  return out;
}

inline std::vector<float> kick() {
  std::vector<float> v(static_cast<size_t>(kSr * 0.5f));
  float phase = 0.0f;
  for (size_t i = 0; i < v.size(); ++i) {
    const float t = static_cast<float>(i) / kSr;
    const float hz = 45.0f + 110.0f * std::exp(-t * 30.0f);
    phase += hz / kSr;
    v[i] = std::sin(kTwoPi * phase) * std::exp(-t * 7.0f) * 0.95f;
  }
  return v;
}

inline std::vector<float> snare() {
  std::vector<float> v(static_cast<size_t>(kSr * 0.3f));
  Noise n;
  float lp = 0.0f;
  for (size_t i = 0; i < v.size(); ++i) {
    const float t = static_cast<float>(i) / kSr;
    lp += (n.next() - lp) * 0.5f;
    const float tone = std::sin(kTwoPi * 185.0f * t) * std::exp(-t * 25.0f);
    v[i] = (lp * std::exp(-t * 14.0f) * 0.8f + tone * 0.5f);
  }
  return v;
}

inline std::vector<float> hat(float seconds, float decay) {
  std::vector<float> v(static_cast<size_t>(kSr * seconds));
  Noise n;
  float prev = 0.0f;
  for (size_t i = 0; i < v.size(); ++i) {
    const float t = static_cast<float>(i) / kSr;
    const float x = n.next();
    v[i] = (x - prev) * 0.45f * std::exp(-t * decay);  // high-passed noise
    prev = x;
  }
  return v;
}

inline std::vector<float> pad() {
  // Three detuned saws a fifth apart, three seconds, made to loop from halfway.
  std::vector<float> v(static_cast<size_t>(kSr * 3.0f));
  const float hz[3] = {110.0f, 110.6f, 164.8f};
  float ph[3] = {0.0f, 0.3f, 0.6f};
  float lp = 0.0f;
  for (size_t i = 0; i < v.size(); ++i) {
    const float t = static_cast<float>(i) / kSr;
    float x = 0.0f;
    for (int k = 0; k < 3; ++k) {
      ph[k] += hz[k] / kSr;
      if (ph[k] >= 1.0f) ph[k] -= 1.0f;
      x += 2.0f * ph[k] - 1.0f;
    }
    lp += (x - lp) * (0.05f + 0.03f * std::sin(kTwoPi * 0.3f * t));
    const float fadeIn = t < 0.4f ? t / 0.4f : 1.0f;
    v[i] = lp * 0.25f * fadeIn;
  }
  return v;
}

inline std::vector<float> bell() {
  std::vector<float> v(static_cast<size_t>(kSr * 2.0f));
  for (size_t i = 0; i < v.size(); ++i) {
    const float t = static_cast<float>(i) / kSr;
    const float mod = std::sin(kTwoPi * 880.0f * 1.41f * t) * 2.0f * std::exp(-t * 3.0f);
    v[i] = std::sin(kTwoPi * 880.0f * t + mod) * std::exp(-t * 2.2f) * 0.6f;
  }
  return v;
}

struct KitSample {
  const char* name;
  std::vector<float> (*make)();
};

inline std::vector<float> closedHat() { return hat(0.12f, 45.0f); }
inline std::vector<float> openHat() { return hat(0.8f, 5.0f); }

inline const KitSample* kitSamples(int& count) {
  static const KitSample kSamples[] = {
      {"kick.wav", kick},       {"snare.wav", snare}, {"hat closed.wav", closedHat},
      {"hat open.wav", openHat}, {"pad.wav", pad},     {"bell.wav", bell},
  };
  count = static_cast<int>(sizeof(kSamples) / sizeof(kSamples[0]));
  return kSamples;
}

// Puts the kit in `pool`. Returns how many went in.
inline int fillPool(sistra::Pool& pool) {
  int count = 0;
  const KitSample* samples = kitSamples(count);
  int added = 0;
  for (int i = 0; i < count; ++i) {
    std::vector<int16_t> pcm = toPcm(samples[i].make());
    sistra::PoolEntry e;
    e.pathHash = sistra::hashText(samples[i].name);
    e.fileSize = static_cast<uint32_t>(pcm.size() * 2 + 44);
    e.fileTime = 1;
    e.frames = static_cast<uint32_t>(pcm.size());
    e.rate = sistra::kSampleRate;
    std::snprintf(e.name, sizeof(e.name), "%s", samples[i].name);
    if (!pool.begin(e, nullptr, nullptr)) continue;
    if (!pool.add(pcm.data(), static_cast<uint32_t>(pcm.size()))) {
      pool.abort();
      continue;
    }
    if (pool.end() >= 0) ++added;
  }
  pool.commit();
  return added;
}

}  // namespace sistra_kit
