// Sistra's voice against a frozen copy of how it used to render: the same notes, with the
// same starts, releases, fades and cutoff changes, must come out the same on all three
// buses. So a faster render loop can't change the sound.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "sistra/voice.h"
#include "sistra_voice_reference.h"
#include "test.h"

using namespace sistra;

namespace {

struct Rng {
  uint32_t s;
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  float unit() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
  int below(int n) { return static_cast<int>(next() % static_cast<uint32_t>(n)); }
  bool chance(float p) { return unit() < p; }
};

// Noise with a tone under it, so the filter and interpolation both have work to do.
std::vector<int16_t> makeSample(Rng& rng, int frames) {
  std::vector<int16_t> d(static_cast<size_t>(frames));
  for (int i = 0; i < frames; ++i) {
    const float tone = 12000.0f * std::sin(0.031f * static_cast<float>(i));
    const float noise = (rng.unit() - 0.5f) * 16000.0f;
    d[static_cast<size_t>(i)] = static_cast<int16_t>(tone + noise);
  }
  return d;
}

VoiceParams randomParams(Rng& rng, const std::vector<int16_t>& data, uint16_t rate) {
  VoiceParams p;
  p.sample.data = data.data();
  p.sample.frames = static_cast<uint32_t>(data.size());
  p.sample.rate = rate;
  p.start = rng.chance(0.3f) ? 0.0f : rng.unit();
  p.end = rng.chance(0.3f) ? 1.0f : rng.unit();
  p.loop = rng.unit();
  p.loopMode = static_cast<LoopMode>(rng.below(static_cast<int>(LoopMode::kCount)));
  p.reverse = rng.chance(0.4f);
  p.pitch = 0.25f * std::pow(16.0f, rng.unit());  // 0.25 to 4
  p.oneShot = rng.chance(0.5f);
  p.attackMs = rng.chance(0.5f) ? 0.0f : rng.unit() * 40.0f;
  p.decayMs = rng.chance(0.4f) ? 0.0f : rng.unit() * 200.0f;
  p.sustain = rng.chance(0.2f) ? 0.0f : rng.unit();
  p.releaseMs = rng.unit() * 120.0f;
  p.filter = static_cast<FilterType>(rng.below(static_cast<int>(FilterType::kCount)));
  p.cutoffHz = 40.0f * std::pow(400.0f, rng.unit());
  p.resonance = rng.unit();
  p.gain = 0.2f + rng.unit();
  p.delaySend = rng.chance(0.4f) ? 0.0f : rng.unit();
  p.reverbSend = rng.chance(0.4f) ? 0.0f : rng.unit();
  return p;
}

}  // namespace

TEST(sistra_voice_sounds_as_it_always_has) {
  Rng rng{0x5157a11u};
  const uint16_t rates[] = {32000, 24000, 16000};
  int compared = 0;
  float worst = 0.0f;
  int failures = 0;
  for (int scenario = 0; scenario < 3000 && failures < 5; ++scenario) {
    // Mostly real lengths, some tiny ones to find the edges.
    const int frames = rng.chance(0.15f) ? 2 + rng.below(200) : 500 + rng.below(20000);
    const std::vector<int16_t> data = makeSample(rng, frames);
    const VoiceParams p = randomParams(rng, data, rates[rng.below(3)]);
    const int offset = rng.chance(0.5f) ? 0 : rng.below(200);

    Voice fast;
    sistra_ref::ReferenceVoice ref;
    fast.start(p, 3, 60, 7, offset);
    ref.start(p, 3, 60, 7, offset);

    const int blocks = 4 + rng.below(120);
    bool bad = false;
    for (int b = 0; b < blocks && !bad; ++b) {
      // Things the engine does to a sounding note, at any frame of a block.
      if (rng.chance(0.05f)) {
        const int at = rng.below(rng.chance(0.2f) ? 300 : kBlockFrames);
        fast.release(at);
        ref.release(at);
      }
      if (rng.chance(0.02f)) {
        const int at = rng.below(rng.chance(0.2f) ? 300 : kBlockFrames);
        fast.fade(at);
        ref.fade(at);
      }
      if (rng.chance(0.05f)) {
        const float hz = 40.0f * std::pow(400.0f, rng.unit());
        const float res = rng.unit();
        fast.setCutoff(hz, res);
        ref.setCutoff(hz, res);
      }
      const float g0 = rng.unit();
      const float g1 = rng.chance(0.7f) ? g0 : rng.unit();

      // The buses already hold other voices' sound.
      float dryA[kBlockFrames], delA[kBlockFrames], revA[kBlockFrames];
      for (int n = 0; n < kBlockFrames; ++n) {
        dryA[n] = rng.unit() - 0.5f;
        delA[n] = rng.unit() - 0.5f;
        revA[n] = rng.unit() - 0.5f;
      }
      float dryB[kBlockFrames], delB[kBlockFrames], revB[kBlockFrames];
      for (int n = 0; n < kBlockFrames; ++n) {
        dryB[n] = dryA[n];
        delB[n] = delA[n];
        revB[n] = revA[n];
      }
      fast.render(dryA, delA, revA, g0, g1);
      ref.render(dryB, delB, revB, g0, g1);

      for (int n = 0; n < kBlockFrames; ++n) {
        const float e = std::max(std::fabs(dryA[n] - dryB[n]),
                                 std::max(std::fabs(delA[n] - delB[n]),
                                          std::fabs(revA[n] - revB[n])));
        worst = std::max(worst, e);
        if (e > 1e-5f) bad = true;
      }
      if (fast.active() != ref.active() || fast.fading() != ref.fading() ||
          fast.releasing() != ref.releasing() ||
          std::fabs(fast.position() - ref.position()) > 1e-6f) {
        bad = true;
      }
      ++compared;
    }
    if (bad) {
      ++failures;
      std::printf("  scenario %d differs (frames %d, rate %u, mode %d, reverse %d, filter %d)\n",
                  scenario, frames, p.sample.rate, static_cast<int>(p.loopMode), p.reverse,
                  static_cast<int>(p.filter));
    }
  }
  CHECK_EQ(failures, 0);
  CHECK(worst <= 1e-5f);
  CHECK(compared > 100000);
}
