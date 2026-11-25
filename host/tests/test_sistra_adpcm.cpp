// The pool's IMA ADPCM: blocks that decode to what was coded, closely enough, and frames
// read across block edges the same as a whole decode.
#include <cmath>
#include <cstdint>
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
};

// Drum-like hits: a noise burst and a falling tone, decaying, every so often, with quiet
// between. The kind of sound ADPCM finds hardest, with jumps in level at block starts.
std::vector<int16_t> hits(uint32_t frames, uint32_t seed) {
  Rng rng{seed};
  std::vector<int16_t> d(frames);
  float level = 0.0f;
  float phase = 0.0f;
  for (uint32_t i = 0; i < frames; ++i) {
    if (i % 3000 == 0) level = 0.3f + 0.7f * rng.unit();
    level *= 0.9993f;
    phase += 0.02f + 0.2f * level;
    const float x = level * (0.5f * std::sin(phase) + 0.5f * (rng.unit() - 0.5f) * 2.0f);
    d[i] = static_cast<int16_t>(x * 30000.0f);
  }
  return d;
}

std::vector<uint8_t> encode(const std::vector<int16_t>& in, int search = adpcm::kSearch) {
  const uint32_t frames = static_cast<uint32_t>(in.size());
  std::vector<uint8_t> out(adpcm::bytesFor(frames));
  int index = 0;
  for (uint32_t b = 0; b < adpcm::blocksFor(frames); ++b) {
    const uint32_t at = b * adpcm::kBlockFrames;
    const uint32_t n = frames - at < adpcm::kBlockFrames ? frames - at : adpcm::kBlockFrames;
    adpcm::encodeBlock(in.data() + at, static_cast<int>(n), index, &out[b * adpcm::kBlockBytes],
                       search);
  }
  return out;
}

std::vector<int16_t> decode(const std::vector<uint8_t>& blocks, uint32_t frames) {
  std::vector<int16_t> out(adpcm::blocksFor(frames) * adpcm::kBlockFrames);
  for (uint32_t b = 0; b < adpcm::blocksFor(frames); ++b) {
    adpcm::decodeBlock(&blocks[b * adpcm::kBlockBytes], &out[b * adpcm::kBlockFrames]);
  }
  out.resize(frames);
  return out;
}

double snr(const std::vector<int16_t>& clean, const std::vector<int16_t>& coded) {
  double signal = 0.0, noise = 0.0;
  for (size_t i = 0; i < clean.size(); ++i) {
    const double e = static_cast<double>(coded[i]) - clean[i];
    signal += static_cast<double>(clean[i]) * clean[i];
    noise += e * e;
  }
  return 10.0 * std::log10(signal / (noise > 0.0 ? noise : 1e-9));
}

}  // namespace

TEST(sistra_adpcm_codes_a_sound_closely) {
  const std::vector<int16_t> in = hits(40000, 7);
  const std::vector<uint8_t> blocks = encode(in);
  CHECK_EQ(static_cast<int>(blocks.size()), 157 * 132);
  const std::vector<int16_t> out = decode(blocks, 40000);
  // Each block's first frame is kept exactly.
  for (uint32_t at = 0; at < 40000; at += adpcm::kBlockFrames) CHECK_EQ(out[at], in[at]);
  // Half of it white noise, so about 19dB: the hiss ADPCM is known for.
  CHECK(snr(in, out) > 18.0);
}

TEST(sistra_adpcm_codes_silence_and_full_scale) {
  std::vector<int16_t> silent(1000, 0);
  const std::vector<int16_t> quiet = decode(encode(silent), 1000);
  int loudest = 0;
  for (int16_t v : quiet) loudest = std::max(loudest, std::abs(static_cast<int>(v)));
  CHECK(loudest <= 2);

  // A tone at full scale, which pushes the predictor against its limits without wrapping.
  std::vector<int16_t> tone(4000);
  for (int i = 0; i < 4000; ++i) {
    tone[static_cast<size_t>(i)] = static_cast<int16_t>(32767.0f * std::sin(0.0864f * static_cast<float>(i)));
  }
  CHECK(snr(tone, decode(encode(tone), 4000)) > 30.0);
}

TEST(sistra_adpcm_searching_near_the_last_step_is_enough) {
  // The board tries the 17 step indices nearest the last block's end, not all 89.
  const std::vector<int16_t> in = hits(96000, 11);
  const double nearby = snr(in, decode(encode(in), 96000));
  const double all = snr(in, decode(encode(in, 88), 96000));
  CHECK(all - nearby < 0.2);
}

TEST(sistra_adpcm_reads_frames_across_blocks) {
  const uint32_t frames = 1500;  // a short last block
  const std::vector<int16_t> in = hits(frames, 3);
  const std::vector<uint8_t> blocks = encode(in);
  const std::vector<int16_t> whole = decode(blocks, frames);
  SampleRef ref;
  ref.blocks = blocks.data();
  ref.frames = frames;
  CHECK(ref.loaded());
  std::vector<int16_t> got(frames);
  int bad = 0;
  for (uint32_t from = 0; from < frames; from += 37) {
    for (uint32_t count : {1u, 2u, 255u, 256u, 257u, 700u}) {
      if (from + count > frames) continue;
      readFrames(ref, from, count, got.data());
      for (uint32_t i = 0; i < count; ++i) bad += got[i] != whole[from + i];
    }
  }
  CHECK_EQ(bad, 0);

  // 16-bit samples read straight through.
  SampleRef pcm;
  pcm.data = in.data();
  pcm.frames = frames;
  readFrames(pcm, 300, 400, got.data());
  for (uint32_t i = 0; i < 400; ++i) bad += got[i] != in[300 + i];
  CHECK_EQ(bad, 0);
}
