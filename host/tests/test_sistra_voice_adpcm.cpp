// Sistra's voice playing an ADPCM sample against the same voice playing that sample's
// decoded frames as 16-bit: the same notes, starts, releases, fades and cutoff changes
// must come out exactly the same on all three buses. Both read the same frames, so any
// difference is the decode window reading the wrong ones.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "sistra/adpcm.h"
#include "sistra/voice.h"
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

std::vector<uint8_t> encodeAll(const std::vector<int16_t>& in) {
  const uint32_t frames = static_cast<uint32_t>(in.size());
  std::vector<uint8_t> out(adpcm::bytesFor(frames));
  int index = 0;
  for (uint32_t b = 0; b < adpcm::blocksFor(frames); ++b) {
    const uint32_t at = b * adpcm::kBlockFrames;
    const uint32_t n = std::min<uint32_t>(adpcm::kBlockFrames, frames - at);
    adpcm::encodeBlock(in.data() + at, static_cast<int>(n), index, &out[b * adpcm::kBlockBytes]);
  }
  return out;
}

}  // namespace

TEST(sistra_voice_plays_adpcm_as_its_frames) {
  Rng rng{0xadc0ded5u};
  const uint16_t rates[] = {32000, 24000, 16000};
  int compared = 0;
  int failures = 0;
  for (int scenario = 0; scenario < 2000 && failures < 5; ++scenario) {
    // Mostly real lengths, some tiny ones, and some just either side of a block's end.
    const int kind = rng.below(10);
    const int frames = kind == 0   ? 2 + rng.below(200)
                       : kind == 1 ? 256 * (1 + rng.below(4)) + rng.below(3) - 1
                                   : 500 + rng.below(20000);
    const std::vector<int16_t> data = makeSample(rng, frames);
    const std::vector<uint8_t> blocks = encodeAll(data);
    std::vector<int16_t> decoded(static_cast<size_t>(frames));
    SampleRef coded;
    coded.blocks = blocks.data();
    coded.frames = static_cast<uint32_t>(frames);
    readFrames(coded, 0, static_cast<uint32_t>(frames), decoded.data());

    VoiceParams p = randomParams(rng, decoded, rates[rng.below(3)]);
    VoiceParams q = p;
    q.sample.data = nullptr;
    q.sample.blocks = blocks.data();
    const int offset = rng.chance(0.5f) ? 0 : rng.below(200);

    Voice pcm;
    Voice adpcm;
    pcm.start(p, 3, 60, 7, offset);
    adpcm.start(q, 3, 60, 7, offset);

    const int count = 4 + rng.below(120);
    bool bad = false;
    for (int b = 0; b < count && !bad; ++b) {
      if (rng.chance(0.05f)) {
        const int at = rng.below(rng.chance(0.2f) ? 300 : kBlockFrames);
        pcm.release(at);
        adpcm.release(at);
      }
      if (rng.chance(0.02f)) {
        const int at = rng.below(rng.chance(0.2f) ? 300 : kBlockFrames);
        pcm.fade(at);
        adpcm.fade(at);
      }
      if (rng.chance(0.05f)) {
        const float hz = 40.0f * std::pow(400.0f, rng.unit());
        const float res = rng.unit();
        pcm.setCutoff(hz, res);
        adpcm.setCutoff(hz, res);
      }
      const float g0 = rng.unit();
      const float g1 = rng.chance(0.7f) ? g0 : rng.unit();
      float dryA[kBlockFrames] = {}, delA[kBlockFrames] = {}, revA[kBlockFrames] = {};
      float dryB[kBlockFrames] = {}, delB[kBlockFrames] = {}, revB[kBlockFrames] = {};
      pcm.render(dryA, delA, revA, g0, g1);
      adpcm.render(dryB, delB, revB, g0, g1);
      for (int n = 0; n < kBlockFrames; ++n) {
        if (dryA[n] != dryB[n] || delA[n] != delB[n] || revA[n] != revB[n]) bad = true;
      }
      if (pcm.active() != adpcm.active() || pcm.position() != adpcm.position()) bad = true;
      ++compared;
    }
    if (bad) {
      ++failures;
      std::printf("  scenario %d differs (frames %d, mode %d, reverse %d, pitch %.2f)\n", scenario,
                  frames, static_cast<int>(p.loopMode), p.reverse, static_cast<double>(p.pitch));
    }
  }
  CHECK_EQ(failures, 0);
  CHECK(compared > 50000);
}
