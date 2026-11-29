// Sistra Cardputer's sound: WAV reading, the pool in flash, voices and the engine.
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "../tools/fake_pool.h"
#include "sistra/adpcm.h"
#include "sistra/backend.h"
#include "sistra/engine.h"
#include "sistra/import.h"
#include "sistra/pool.h"
#include "sistra/voice.h"
#include "sistra/wav.h"
#include "test.h"

using namespace sistra;

namespace {

constexpr float kTwoPi = 6.2831853f;

void put16(std::vector<uint8_t>& v, uint16_t x) {
  v.push_back(static_cast<uint8_t>(x));
  v.push_back(static_cast<uint8_t>(x >> 8));
}
void put32(std::vector<uint8_t>& v, uint32_t x) {
  put16(v, static_cast<uint16_t>(x));
  put16(v, static_cast<uint16_t>(x >> 16));
}
void tag(std::vector<uint8_t>& v, const char* t) { v.insert(v.end(), t, t + 4); }

struct WavSpec {
  uint16_t format = 1;
  uint16_t channels = 1;
  uint16_t bits = 16;
  uint32_t rate = 32000;
  bool extensible = false;
  bool listFirst = false;  // a LIST chunk before fmt, odd-sized, so it needs its pad byte
  uint32_t claimExtra = 0;  // data chunk says it's this much longer than it is
};

// A WAV of `frames` frames, each channel `fn(frame, channel)` in -1..1.
template <typename Fn>
std::vector<uint8_t> makeWav(const WavSpec& spec, int frames, Fn fn) {
  std::vector<uint8_t> data;
  for (int i = 0; i < frames; ++i) {
    for (int c = 0; c < spec.channels; ++c) {
      const float s = fn(i, c);
      if (spec.format == 3) {
        uint32_t raw;
        std::memcpy(&raw, &s, 4);
        put32(data, raw);
      } else if (spec.bits == 8) {
        data.push_back(static_cast<uint8_t>(std::lrintf(s * 127.0f) + 128));
      } else if (spec.bits == 16) {
        put16(data, static_cast<uint16_t>(static_cast<int16_t>(std::lrintf(s * 32767.0f))));
      } else if (spec.bits == 24) {
        const int32_t v = static_cast<int32_t>(std::lrintf(s * 8388607.0f));
        data.push_back(static_cast<uint8_t>(v));
        data.push_back(static_cast<uint8_t>(v >> 8));
        data.push_back(static_cast<uint8_t>(v >> 16));
      } else {
        put32(data, static_cast<uint32_t>(static_cast<int32_t>(s * 2147483000.0f)));
      }
    }
  }
  std::vector<uint8_t> w;
  tag(w, "RIFF");
  put32(w, 0);
  tag(w, "WAVE");
  if (spec.listFirst) {
    tag(w, "LIST");
    put32(w, 5);
    tag(w, "INFO");
    w.push_back('x');
    w.push_back(0);  // pad
  }
  tag(w, "fmt ");
  put32(w, spec.extensible ? 40 : 16);
  put16(w, spec.extensible ? 0xFFFE : spec.format);
  put16(w, spec.channels);
  put32(w, spec.rate);
  const uint16_t align = static_cast<uint16_t>(spec.channels * spec.bits / 8);
  put32(w, spec.rate * align);
  put16(w, align);
  put16(w, spec.bits);
  if (spec.extensible) {
    put16(w, 22);
    put16(w, spec.bits);
    put32(w, 0);
    put16(w, spec.format);  // the GUID's first two bytes
    for (int i = 0; i < 14; ++i) w.push_back(0);
  }
  tag(w, "data");
  put32(w, static_cast<uint32_t>(data.size()) + spec.claimExtra);
  w.insert(w.end(), data.begin(), data.end());
  return w;
}

std::vector<uint8_t> sineWav(uint32_t rate, int frames, float hz, uint16_t bits = 16) {
  WavSpec spec;
  spec.rate = rate;
  spec.bits = bits;
  return makeWav(spec, frames, [&](int i, int) {
    return 0.5f * std::sin(kTwoPi * hz * static_cast<float>(i) / static_cast<float>(rate));
  });
}

// Converts a whole WAV the way Importer does, but to a vector.
std::vector<int16_t> convertAll(std::vector<uint8_t> bytes, uint32_t rate) {
  MemorySource src(std::move(bytes));
  WavInfo info;
  if (parseWav(src, info) != WavError::None) return {};
  WavConverter conv;
  conv.begin(info, rate);
  std::vector<int16_t> out(conv.outputFrames() + 8);
  int made = 0;
  const int stride = info.bytesPerFrame();
  std::vector<uint8_t> chunk(static_cast<size_t>(stride) * 300);
  for (uint32_t done = 0; done < info.frames;) {
    const uint32_t n = std::min<uint32_t>(300, info.frames - done);
    src.read(info.dataOffset + done * stride, chunk.data(), n * stride);
    made += conv.process(chunk.data(), static_cast<int>(n), out.data() + made,
                         static_cast<int>(out.size()) - made);
    done += n;
  }
  made += conv.finish(out.data() + made);
  out.resize(static_cast<size_t>(made));
  return out;
}

int zeroCrossings(const std::vector<int16_t>& v, size_t from, size_t to) {
  int n = 0;
  for (size_t i = from + 1; i < to && i < v.size(); ++i) {
    if ((v[i - 1] < 0) != (v[i] < 0)) ++n;
  }
  return n;
}

float rms(const float* v, int n) {
  float s = 0.0f;
  for (int i = 0; i < n; ++i) s += v[i] * v[i];
  return std::sqrt(s / static_cast<float>(n));
}

// A sample in plain memory, for the voice tests.
struct Clip {
  std::vector<int16_t> data;
  SampleRef ref() const {
    SampleRef r;
    r.data = data.data();
    r.frames = static_cast<uint32_t>(data.size());
    r.rate = kSampleRate;
    return r;
  }
};

Clip constantClip(int frames, int16_t value) { return Clip{std::vector<int16_t>(frames, value)}; }

Clip rampClip(int frames) {
  Clip c;
  for (int i = 0; i < frames; ++i) c.data.push_back(static_cast<int16_t>(i % 30000));
  return c;
}

Clip sineClip(int frames, float hz) {
  Clip c;
  for (int i = 0; i < frames; ++i) {
    c.data.push_back(static_cast<int16_t>(
        16000.0f * std::sin(kTwoPi * hz * static_cast<float>(i) / kSampleRate)));
  }
  return c;
}

// Renders `blocks` blocks of one voice into a vector.
std::vector<float> renderVoice(Voice& v, int blocks) {
  std::vector<float> out;
  for (int b = 0; b < blocks; ++b) {
    float dry[kBlockFrames] = {};
    float d[kBlockFrames] = {};
    float r[kBlockFrames] = {};
    v.render(dry, d, r, 1.0f, 1.0f);
    out.insert(out.end(), dry, dry + kBlockFrames);
  }
  return out;
}

bool noneInUse(const PoolEntry&, void*) { return false; }

PoolEntry fileEntry(const char* path, uint32_t size = 100, uint32_t time = 1) {
  PoolEntry e;
  e.pathHash = hashText(path);
  e.fileSize = size;
  e.fileTime = time;
  std::snprintf(e.name, sizeof(e.name), "%s", path);
  return e;
}

// Writes `frames` frames of `value` into the pool as one sample.
int addSample(Pool& pool, const char* path, uint32_t frames, int16_t value,
              Pool::InUse inUse = noneInUse, void* context = nullptr, uint16_t rate = 32000) {
  PoolEntry e = fileEntry(path);
  e.frames = frames;
  e.rate = rate;
  if (!pool.begin(e, inUse, context)) return -1;
  std::vector<int16_t> data(frames, value);
  if (!pool.add(data.data(), frames)) return -1;
  return pool.end();
}

}  // namespace

// ---- WAV ----

TEST(sistra_wav_reads_plain_16bit) {
  MemorySource src(sineWav(32000, 1000, 440.0f));
  WavInfo info;
  CHECK(parseWav(src, info) == WavError::None);
  CHECK_EQ(info.channels, 1);
  CHECK_EQ(info.bits, 16);
  CHECK_EQ(info.rate, 32000);
  CHECK_EQ(info.frames, 1000);
  CHECK_EQ(info.dataOffset, 44);
}

TEST(sistra_wav_finds_chunks_in_any_order_with_padding) {
  WavSpec spec;
  spec.listFirst = true;
  spec.channels = 2;
  spec.bits = 24;
  spec.rate = 44100;
  MemorySource src(makeWav(spec, 500, [](int, int) { return 0.25f; }));
  WavInfo info;
  CHECK(parseWav(src, info) == WavError::None);
  CHECK_EQ(info.channels, 2);
  CHECK_EQ(info.bits, 24);
  CHECK_EQ(info.frames, 500);
}

TEST(sistra_wav_reads_extensible_and_float) {
  WavSpec spec;
  spec.extensible = true;
  spec.format = 3;
  spec.bits = 32;
  MemorySource src(makeWav(spec, 200, [](int, int) { return 0.5f; }));
  WavInfo info;
  CHECK(parseWav(src, info) == WavError::None);
  CHECK_EQ(info.format, 3);
  std::vector<int16_t> out = convertAll(src.bytes(), 32000);
  CHECK(!out.empty());
  CHECK(std::abs(out[50] - 16383) <= 2);
}

TEST(sistra_wav_cuts_a_data_chunk_that_claims_too_much) {
  WavSpec spec;
  spec.claimExtra = 100000;
  MemorySource src(makeWav(spec, 300, [](int, int) { return 0.1f; }));
  WavInfo info;
  CHECK(parseWav(src, info) == WavError::None);
  CHECK_EQ(info.frames, 300);
}

TEST(sistra_wav_refuses_what_it_cant_play) {
  WavInfo info;
  std::vector<uint8_t> junk(100, 'x');
  MemorySource notWav(junk);
  CHECK(parseWav(notWav, info) == WavError::NotWav);
  WavSpec adpcm;
  adpcm.format = 2;
  adpcm.bits = 4;
  MemorySource compressed(makeWav(adpcm, 10, [](int, int) { return 0.0f; }));
  CHECK(parseWav(compressed, info) == WavError::Unsupported);
  WavSpec empty;
  MemorySource nothing(makeWav(empty, 0, [](int, int) { return 0.0f; }));
  CHECK(parseWav(nothing, info) == WavError::NoData);
}

TEST(sistra_wav_mixes_channels_and_reads_every_width) {
  for (uint16_t bits : {8, 16, 24, 32}) {
    WavSpec spec;
    spec.channels = 2;
    spec.bits = bits;
    // Left 0.6, right 0.2: mono is 0.4.
    std::vector<int16_t> out =
        convertAll(makeWav(spec, 100, [](int, int c) { return c == 0 ? 0.6f : 0.2f; }), 32000);
    CHECK(out.size() >= 98);
    CHECK(std::abs(out[40] - 13107) < 300);
  }
}

TEST(sistra_wav_converts_rates_and_keeps_pitch) {
  // A second of 1kHz at 44.1kHz, 48kHz and 22.05kHz, to 32kHz and to 16kHz.
  for (uint32_t from : {44100u, 48000u, 22050u, 32000u}) {
    for (uint32_t to : {32000u, 16000u}) {
      std::vector<int16_t> out = convertAll(sineWav(from, static_cast<int>(from), 1000.0f), to);
      CHECK(std::abs(static_cast<int>(out.size()) - static_cast<int>(to)) <= 2);
      // 1kHz crosses zero 2000 times a second, so about 1600 in the middle 80%.
      const int crossings = zeroCrossings(out, out.size() / 10, out.size() * 9 / 10);
      CHECK(std::abs(crossings - 1600) <= 4);
    }
  }
}

TEST(sistra_wav_filters_out_what_would_alias) {
  // 14kHz is fine at 44.1kHz but over the 8kHz limit at 16kHz: it should all but vanish.
  std::vector<int16_t> out = convertAll(sineWav(44100, 44100, 14000.0f), 16000);
  int peak = 0;
  for (size_t i = 2000; i < out.size(); ++i) peak = std::max(peak, std::abs(static_cast<int>(out[i])));
  CHECK(peak < 600);  // 0.5 full scale in, under -30dB out
}

TEST(sistra_wav_same_rate_copies_every_frame) {
  std::vector<int16_t> out = convertAll(sineWav(32000, 1000, 440.0f), 32000);
  CHECK_EQ(out.size(), 1000);
}

TEST(sistra_wav_header_round_trips) {
  uint8_t header[kWavHeaderBytes];
  writeWavHeader(header, 32000, 1234);
  std::vector<uint8_t> file(header, header + kWavHeaderBytes);
  file.resize(file.size() + 1234 * 2, 0);
  MemorySource src(file);
  WavInfo info;
  CHECK(parseWav(src, info) == WavError::None);
  CHECK_EQ(info.frames, 1234);
  CHECK_EQ(info.rate, 32000);
}

// ---- Pool ----

TEST(sistra_pool_starts_empty_and_survives_a_remount) {
  RamPoolStorage flash(1024 * 1024);
  Pool pool(flash);
  CHECK(pool.mount());
  CHECK_EQ(pool.count(), 0);
  CHECK(addSample(pool, "kick.wav", 5000, 1234) >= 0);
  CHECK(addSample(pool, "snare.wav", 9000, -77) >= 0);
  CHECK(pool.commit());

  Pool again(flash);
  CHECK(again.mount());
  CHECK_EQ(again.count(), 2);
  const int snare = again.findByHash(hashText("snare.wav"));
  CHECK(snare >= 0);
  CHECK_EQ(again.entry(snare).frames, 9000);
  CHECK_EQ(again.frames(snare)[8999], -77);
  CHECK_EQ(again.entry(snare).peak, 77);
  CHECK_EQ(again.entry(snare).offset % PoolStorage::kSector, 0);
}

TEST(sistra_pool_keeps_the_older_directory_when_the_newer_is_damaged) {
  RamPoolStorage flash(1024 * 1024);
  Pool pool(flash);
  pool.mount();
  addSample(pool, "a.wav", 1000, 1);
  pool.commit();  // generation 1, in copy A
  addSample(pool, "b.wav", 1000, 2);
  pool.commit();  // generation 2, in copy B
  // Spoil copy B's entries.
  flash.raw()[Pool::kDirectoryBytes + 40] ^= 0xFF;
  Pool again(flash);
  CHECK(again.mount());
  CHECK_EQ(again.count(), 1);
  CHECK(again.findByHash(hashText("a.wav")) >= 0);
}

TEST(sistra_pool_finds_by_file_identity_and_rate) {
  RamPoolStorage flash(512 * 1024);
  Pool pool(flash);
  pool.mount();
  addSample(pool, "pad.wav", 3000, 5);
  const uint32_t h = hashText("pad.wav");
  CHECK(pool.find(h, 100, 1, 32000) >= 0);
  CHECK(pool.find(h, 101, 1, 32000) < 0);  // the file changed
  CHECK(pool.find(h, 100, 1, 16000) < 0);  // not at that rate
}

TEST(sistra_pool_replaces_an_older_copy_of_the_same_file) {
  RamPoolStorage flash(512 * 1024);
  Pool pool(flash);
  pool.mount();
  addSample(pool, "loop.wav", 3000, 5);
  addSample(pool, "loop.wav", 4000, 6);
  CHECK_EQ(pool.count(), 1);
  CHECK_EQ(pool.entry(0).frames, 4000);
}

namespace {
struct Pinned {
  std::vector<uint32_t> hashes;
};
bool pinnedInUse(const PoolEntry& e, void* context) {
  for (uint32_t h : static_cast<Pinned*>(context)->hashes) {
    if (h == e.pathHash) return true;
  }
  return false;
}
}  // namespace

TEST(sistra_pool_wraps_round_and_pushes_out_the_oldest) {
  // Room for 7 samples of 64KB after the directory.
  RamPoolStorage flash(Pool::kDataStart + 7 * 65536);
  Pool pool(flash);
  pool.mount();
  char name[16];
  for (int i = 0; i < 10; ++i) {
    std::snprintf(name, sizeof(name), "s%d.wav", i);
    CHECK(addSample(pool, name, 32768, static_cast<int16_t>(i)) >= 0);
  }
  CHECK_EQ(pool.count(), 7);
  CHECK(pool.findByHash(hashText("s0.wav")) < 0);
  CHECK(pool.findByHash(hashText("s2.wav")) < 0);
  CHECK(pool.findByHash(hashText("s3.wav")) >= 0);
  const int last = pool.findByHash(hashText("s9.wav"));
  CHECK_EQ(pool.frames(last)[100], 9);
}

TEST(sistra_pool_leaves_samples_in_use_alone) {
  RamPoolStorage flash(Pool::kDataStart + 4 * 65536);
  Pool pool(flash);
  pool.mount();
  Pinned pinned;
  pinned.hashes.push_back(hashText("keep.wav"));
  addSample(pool, "keep.wav", 32768, 42);
  addSample(pool, "b.wav", 32768, 1);
  addSample(pool, "c.wav", 32768, 2);
  addSample(pool, "d.wav", 32768, 3);
  // Full. The next one wraps, and has to go past keep.wav.
  CHECK(addSample(pool, "e.wav", 32768, 4, pinnedInUse, &pinned) >= 0);
  const int keep = pool.findByHash(hashText("keep.wav"));
  CHECK(keep >= 0);
  CHECK_EQ(pool.frames(keep)[0], 42);
  CHECK(pool.findByHash(hashText("b.wav")) < 0);
  // With everything pinned there's no room, and nothing is lost.
  pinned.hashes = {hashText("keep.wav"), hashText("e.wav"), hashText("c.wav"),
                   hashText("d.wav")};
  CHECK(addSample(pool, "f.wav", 32768, 5, pinnedInUse, &pinned) < 0);
  CHECK_EQ(pool.count(), 4);
  // Too big for the whole pool.
  CHECK(addSample(pool, "huge.wav", 5 * 32768, 5) < 0);
}

TEST(sistra_pool_wears_evenly) {
  RamPoolStorage flash(Pool::kDataStart + 64 * PoolStorage::kSector);
  Pool pool(flash);
  pool.mount();
  char name[16];
  // Odd sizes, many times round.
  for (int i = 0; i < 400; ++i) {
    std::snprintf(name, sizeof(name), "w%d.wav", i % 37);
    addSample(pool, name, 2048u * (1 + i % 5) + 100, 1);
  }
  // No sector is worn much more than the average. The last few can be worn less: a
  // sample that doesn't fit before the end goes back to the start.
  const uint32_t first = Pool::kDataStart / PoolStorage::kSector;
  const uint32_t last = flash.size() / PoolStorage::kSector;
  uint32_t total = 0;
  int light = 0;
  for (uint32_t s = first; s < last; ++s) total += flash.erasesOf(s);
  const uint32_t mean = total / (last - first);
  for (uint32_t s = first; s < last; ++s) light += flash.erasesOf(s) < mean / 2 ? 1 : 0;
  CHECK(flash.maxErases(first) <= mean + 3);
  CHECK(light <= 6);
}

TEST(sistra_pool_import_converts_a_wav) {
  RamPoolStorage flash(1024 * 1024);
  Pool pool(flash);
  pool.mount();
  MemorySource wav(sineWav(44100, 44100 / 2, 500.0f));
  static Importer importer;
  int index = -1;
  CHECK(importer.run(wav, pool, fileEntry("tone.wav"), 32000, noneInUse, nullptr, nullptr,
                     nullptr, &index) == ImportResult::Ok);
  CHECK(index >= 0);
  CHECK(std::abs(static_cast<int>(pool.entry(index).frames) - 16000) <= 2);
  CHECK(pool.entry(index).peak > 16000 && pool.entry(index).peak < 16500);
  // Again: it's already there.
  CHECK(importer.run(wav, pool, fileEntry("tone.wav"), 32000, noneInUse, nullptr) ==
        ImportResult::AlreadyThere);
  // At half rate it's a second copy.
  CHECK(importer.run(wav, pool, fileEntry("tone.wav"), 16000, noneInUse, nullptr, nullptr,
                     nullptr, &index) == ImportResult::Ok);
  CHECK_EQ(pool.entry(index).rate, 16000);
  CHECK_EQ(pool.count(), 2);
  // And at 24kHz, a third: three quarters of the 32kHz frames.
  CHECK(importer.run(wav, pool, fileEntry("tone.wav"), 24000, noneInUse, nullptr, nullptr,
                     nullptr, &index) == ImportResult::Ok);
  CHECK_EQ(pool.entry(index).rate, 24000);
  CHECK(std::abs(static_cast<int>(pool.entry(index).frames) - 12000) <= 2);
  CHECK_EQ(pool.count(), 3);
  // All three rates survive the directory being read back.
  CHECK(pool.commit());
  Pool again(flash);
  again.mount();
  CHECK_EQ(again.count(), 3);
  CHECK(again.find(hashText("tone.wav"), 100, 1, 24000) >= 0);
  std::vector<uint8_t> bad(64, 0);
  MemorySource junk(bad);
  CHECK(importer.run(junk, pool, fileEntry("bad.wav"), 32000, noneInUse, nullptr) ==
        ImportResult::BadFile);
}

TEST(sistra_pool_import_keeps_adpcm) {
  RamPoolStorage flash(1024 * 1024);
  Pool pool(flash);
  pool.mount();
  MemorySource wav(sineWav(44100, 44100 / 2, 500.0f));
  static Importer importer;
  int pcm = -1;
  int coded = -1;
  CHECK(importer.run(wav, pool, fileEntry("tone.wav"), 32000, noneInUse, nullptr, nullptr,
                     nullptr, &pcm) == ImportResult::Ok);
  const uint32_t before = pool.usedBytes();
  const uint16_t kept = 32000 | kAdpcmBit;
  CHECK(importer.run(wav, pool, fileEntry("tone.wav"), kept, noneInUse, nullptr, nullptr,
                     nullptr, &coded) == ImportResult::Ok);
  CHECK_EQ(pool.count(), 2);  // a copy of its own, beside the 16-bit one
  const PoolEntry& e = pool.entry(coded);
  CHECK_EQ(e.rate, kept);
  CHECK_EQ(e.frames, pool.entry(pcm).frames);
  CHECK_EQ(e.peak, pool.entry(pcm).peak);
  // A quarter of the room, give or take the block headers and a sector.
  const uint32_t room = pool.usedBytes() - before;
  CHECK(room <= adpcm::bytesFor(e.frames) + PoolStorage::kSector);
  CHECK(room < pool.entry(pcm).frames * 2u / 2u);
  CHECK(pool.find(hashText("tone.wav"), 100, 1, kept) == coded);

  // The blocks are exactly the 16-bit copy's frames coded.
  const uint32_t frames = e.frames;
  std::vector<uint8_t> expect(adpcm::bytesFor(frames));
  int index = 0;
  for (uint32_t b = 0; b < adpcm::blocksFor(frames); ++b) {
    const uint32_t at = b * adpcm::kBlockFrames;
    const uint32_t n = std::min<uint32_t>(adpcm::kBlockFrames, frames - at);
    adpcm::encodeBlock(pool.frames(pcm) + at, static_cast<int>(n), index,
                       &expect[b * adpcm::kBlockBytes]);
  }
  CHECK(std::memcmp(pool.bytes(e), expect.data(), expect.size()) == 0);

  // Ready to play: blocks, no frames, and the rate in Hz.
  const SampleRef ref = sampleRef(pool, coded);
  CHECK(ref.blocks == pool.bytes(e));
  CHECK(ref.data == nullptr);
  CHECK(ref.loaded());
  CHECK_EQ(ref.rate, 32000);
  CHECK_EQ(ref.frames, frames);
  CHECK(sampleRef(pool, pcm).blocks == nullptr);

  CHECK(pool.commit());
  Pool again(flash);
  again.mount();
  CHECK_EQ(again.count(), 2);
  CHECK(again.find(hashText("tone.wav"), 100, 1, kept) >= 0);
}

TEST(sistra_pool_knows_what_a_second_takes) {
  CHECK_EQ(Pool::bytesPerSecond(32000), 64000);
  CHECK_EQ(Pool::bytesPerSecond(24000), 48000);
  CHECK_EQ(Pool::bytesPerSecond(16000), 32000);
  // 125 blocks of 132 bytes: about a quarter.
  CHECK_EQ(Pool::bytesPerSecond(32000 | kAdpcmBit), 16500);
}

TEST(sistra_pool_wraps_round_with_both_kinds) {
  // Room for 6 samples of 64KB, or about four times as many coded.
  RamPoolStorage flash(Pool::kDataStart + 6 * 65536);
  Pool pool(flash);
  pool.mount();
  char name[16];
  const uint16_t kept = 32000 | kAdpcmBit;
  for (int i = 0; i < 40; ++i) {
    std::snprintf(name, sizeof(name), "m%d.wav", i);
    const bool coded = i % 3 != 0;
    CHECK(addSample(pool, name, 32768, static_cast<int16_t>(100 * i), noneInUse, nullptr,
                    coded ? kept : 32000) >= 0);
  }
  // Whatever's left reads back as written, and nothing overlaps.
  for (int i = 0; i < pool.count(); ++i) {
    const PoolEntry& e = pool.entry(i);
    int n = -1;
    std::sscanf(e.name, "m%d.wav", &n);
    int16_t first = 0;
    readFrames(sampleRef(pool, i), 1000, 1, &first);
    CHECK(std::abs(first - 100 * n) <= 2);
    const uint32_t bytes = poolAdpcm(e.rate) ? adpcm::bytesFor(e.frames) : e.frames * 2u;
    for (int j = 0; j < pool.count(); ++j) {
      if (j == i) continue;
      const PoolEntry& o = pool.entry(j);
      CHECK(o.offset >= e.offset + bytes || o.offset < e.offset);
    }
  }
  CHECK(pool.count() > 6);
}

// ---- Voice ----

TEST(sistra_voice_starts_on_the_exact_frame) {
  Clip clip = constantClip(4000, 16384);
  VoiceParams p;
  p.sample = clip.ref();
  Voice v;
  v.start(p, 0, 60, 1, 37);
  std::vector<float> out = renderVoice(v, 2);
  CHECK(out[36] == 0.0f);
  CHECK(std::fabs(out[37] - 0.5f) < 0.01f);
}

TEST(sistra_voice_plays_to_the_end_and_stops) {
  Clip clip = constantClip(1000, 16384);
  VoiceParams p;
  p.sample = clip.ref();
  Voice v;
  v.start(p, 0, 60, 1, 0);
  std::vector<float> out = renderVoice(v, 20);
  CHECK(!v.active());
  CHECK(out[500] > 0.4f);
  CHECK(out[1001] == 0.0f);
  // The last frames fade, in case the sample doesn't end at zero.
  CHECK(out[995] < 0.2f);
}

TEST(sistra_voice_pitch_and_reverse) {
  Clip clip = rampClip(6400);
  VoiceParams p;
  p.sample = clip.ref();
  p.pitch = 2.0f;
  Voice v;
  v.start(p, 0, 60, 1, 0);
  renderVoice(v, 49);  // 3136 frames, 6272 of the sample
  CHECK(v.active());
  renderVoice(v, 2);
  CHECK(!v.active());

  p.pitch = 1.0f;
  p.reverse = true;
  v.start(p, 0, 60, 1, 0);
  std::vector<float> out = renderVoice(v, 2);
  // Backwards: values fall.
  CHECK(out[100] > out[120]);
}

TEST(sistra_voice_start_and_end_trim) {
  Clip clip = rampClip(10000);
  VoiceParams p;
  p.sample = clip.ref();
  p.start = 0.5f;
  p.end = 0.6f;
  Voice v;
  v.start(p, 0, 60, 1, 0);
  std::vector<float> out = renderVoice(v, 20);
  // After the short ramp-in, it's playing from frame 5000.
  CHECK(std::fabs(out[20] - 5020.0f / 32768.0f) < 0.002f);
  CHECK(!v.active());
}

TEST(sistra_voice_loops_until_released) {
  Clip clip = sineClip(2000, 400.0f);
  VoiceParams p;
  p.sample = clip.ref();
  p.loopMode = LoopMode::Forward;
  p.loop = 0.5f;
  p.oneShot = true;  // a loop follows its gate whatever this says
  p.releaseMs = 10.0f;
  for (LoopMode mode : {LoopMode::Forward, LoopMode::PingPong}) {
    p.loopMode = mode;
    Voice v;
    v.start(p, 0, 60, 1, 0);
    std::vector<float> out = renderVoice(v, 200);  // 0.4s, many times the sample
    CHECK(v.active());
    CHECK(rms(&out[out.size() - 640], 640) > 0.2f);
    v.release(0);
    renderVoice(v, 15);  // 30ms
    CHECK(!v.active());
  }
}

TEST(sistra_voice_one_shot_ignores_the_gate) {
  Clip clip = constantClip(8000, 10000);
  VoiceParams p;
  p.sample = clip.ref();
  Voice v;
  v.start(p, 0, 60, 1, 0);
  v.release(0);
  renderVoice(v, 10);
  CHECK(v.active());
  p.oneShot = false;
  p.releaseMs = 5.0f;
  v.start(p, 0, 60, 1, 0);
  v.release(0);
  renderVoice(v, 10);
  CHECK(!v.active());
}

TEST(sistra_voice_envelope_decays_to_nothing) {
  Clip clip = constantClip(32000, 16384);
  VoiceParams p;
  p.sample = clip.ref();
  p.decayMs = 50.0f;
  p.sustain = 0.0f;
  Voice v;
  v.start(p, 0, 60, 1, 0);
  std::vector<float> out = renderVoice(v, 60);
  CHECK(out[0] > 0.45f);
  CHECK(out[800] < 0.1f);  // 25ms in, well down
  CHECK(!v.active());
}

TEST(sistra_voice_fade_is_quick_and_smooth) {
  Clip clip = constantClip(32000, 16384);
  VoiceParams p;
  p.sample = clip.ref();
  Voice v;
  v.start(p, 0, 60, 1, 0);
  renderVoice(v, 1);
  v.fade(10);
  std::vector<float> out = renderVoice(v, 2);
  CHECK(!v.active());
  float jump = 0.0f;
  for (size_t i = 1; i < out.size(); ++i) jump = std::max(jump, std::fabs(out[i] - out[i - 1]));
  CHECK(jump < 0.02f);
  CHECK(out[9] > 0.45f);
}

TEST(sistra_voice_lowpass_takes_off_the_top) {
  Clip high = sineClip(16000, 6000.0f);
  VoiceParams p;
  p.sample = high.ref();
  Voice v;
  v.start(p, 0, 60, 1, 0);
  std::vector<float> open = renderVoice(v, 50);
  p.filter = FilterType::LowPass;
  p.cutoffHz = 500.0f;
  v.start(p, 0, 60, 1, 0);
  std::vector<float> closed = renderVoice(v, 50);
  CHECK(rms(&closed[1600], 1000) < rms(&open[1600], 1000) * 0.05f);
  p.filter = FilterType::HighPass;
  p.cutoffHz = 500.0f;
  v.start(p, 0, 60, 1, 0);
  std::vector<float> passed = renderVoice(v, 50);
  CHECK(rms(&passed[1600], 1000) > rms(&open[1600], 1000) * 0.9f);
}

// ---- Engine ----

TEST(sistra_engine_mono_track_retriggers_without_a_click) {
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  FxParams fx;
  fx.delayReturn = 0.0f;
  fx.reverbReturn = 0.0f;
  fx.master = 1.0f;
  engine->setFx(fx);
  engine->setTrackGain(0, 1.0f);
  Clip clip = sineClip(32000, 200.0f);
  VoiceParams p;
  p.sample = clip.ref();
  p.gain = 0.5f;
  std::vector<float> out;
  float block[kBlockFrames];
  engine->noteOn(0, p, 60, 0, 0, 1);
  for (int b = 0; b < 20; ++b) {
    if (b == 10) engine->noteOn(0, p, 60, 20, 0, 1);
    engine->render(block);
    out.insert(out.end(), block, block + kBlockFrames);
  }
  float jump = 0.0f;
  for (size_t i = 1; i < out.size(); ++i) jump = std::max(jump, std::fabs(out[i] - out[i - 1]));
  CHECK(jump < 0.05f);
  // The old note has faded by now, so only one voice is going.
  CHECK_EQ(engine->activeVoices(), 1);
}

TEST(sistra_engine_choke_group_cuts_the_other_track) {
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  Clip clip = constantClip(32000, 8000);
  VoiceParams p;
  p.sample = clip.ref();
  float block[kBlockFrames];
  engine->noteOn(2, p, 60, 0, 1, 1);  // open hat
  engine->render(block);
  engine->noteOn(3, p, 60, 0, 1, 1);  // closed hat, same group
  engine->render(block);
  engine->render(block);
  CHECK_EQ(engine->activeVoices(), 1);
  CHECK(engine->playhead(3) >= 0.0f);
  CHECK(engine->playhead(2) < 0.0f);
  // Group 0 doesn't choke.
  engine->noteOn(4, p, 60, 0, 0, 1);
  engine->render(block);
  CHECK_EQ(engine->activeVoices(), 2);
}

TEST(sistra_engine_poly_track_keeps_its_notes) {
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  Clip clip = constantClip(32000, 4000);
  VoiceParams p;
  p.sample = clip.ref();
  p.oneShot = false;
  float block[kBlockFrames];
  for (uint8_t n = 0; n < 6; ++n) engine->noteOn(5, p, static_cast<uint8_t>(60 + n), 0, 0, 4);
  for (int i = 0; i < 3; ++i) engine->render(block);
  CHECK_EQ(engine->activeVoices(), 4);
  engine->noteOff(5, 65, 0);
  for (int i = 0; i < 40; ++i) engine->render(block);
  CHECK_EQ(engine->activeVoices(), 3);
}

TEST(sistra_engine_steals_when_every_voice_is_busy) {
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  Clip clip = constantClip(32000, 1000);
  VoiceParams p;
  p.sample = clip.ref();
  for (int i = 0; i < 40; ++i) engine->noteOn(i % kTracks, p, 60, 0, 0, 8);
  CHECK(engine->activeVoices() <= Engine::kVoices);
  float block[kBlockFrames];
  engine->render(block);
  CHECK(engine->activeVoices() > 0);
}

TEST(sistra_engine_mute_glides_and_output_stays_in_range) {
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  Clip clip = constantClip(64000, 32767);
  VoiceParams p;
  p.sample = clip.ref();
  for (int t = 0; t < kTracks; ++t) engine->noteOn(t, p, 60, 0, 0, 1);
  float block[kBlockFrames];
  float peak = 0.0f;
  for (int b = 0; b < 50; ++b) {
    engine->render(block);
    for (float x : block) peak = std::max(peak, std::fabs(x));
  }
  CHECK(peak <= 1.0f);
  CHECK(peak > 0.9f);
  for (int t = 0; t < kTracks; ++t) engine->setTrackGain(t, 0.0f);
  for (int b = 0; b < 50; ++b) engine->render(block);
  CHECK(std::fabs(block[63]) < 0.001f);
}

TEST(sistra_engine_sends_reach_the_effects) {
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  Clip clip = constantClip(400, 16000);
  VoiceParams p;
  p.sample = clip.ref();
  p.delaySend = 1.0f;
  FxParams fx;
  fx.delayFrames = 3200;  // 100ms
  fx.delayFeedback = 0.0f;
  fx.reverbReturn = 0.0f;
  engine->setFx(fx);
  engine->noteOn(0, p, 60, 0, 0, 1);
  std::vector<float> out;
  float block[kBlockFrames];
  for (int b = 0; b < 400; ++b) {
    engine->render(block);
    out.insert(out.end(), block, block + kBlockFrames);
  }
  // Silence after the hit, then the echo once the delay has glided to 100ms.
  CHECK(rms(&out[1000], 500) < 0.01f);
  float late = 0.0f;
  for (size_t i = 3000; i < out.size(); ++i) late = std::max(late, std::fabs(out[i]));
  CHECK(late > 0.05f);
}

TEST(sistra_engine_fits_in_ram) {
  // The board has no PSRAM; the engine has to leave room for everything else. About 12KB
  // of it is the voices' ADPCM decode windows; the board's heap is measured with them in
  // docs/sistra.md.
  CHECK(sizeof(Engine) <= 96 * 1024);
}

// ---- Modulation

namespace {

struct ModRig {
  std::unique_ptr<Engine> engine = std::make_unique<Engine>();
  ModRig() {
    engine->prepare();
    FxParams fx;
    fx.delayReturn = 0.0f;
    fx.reverbReturn = 0.0f;
    fx.master = 1.0f;
    engine->setFx(fx);
    for (int t = 0; t < kTracks; ++t) engine->setTrackGain(t, 1.0f);
    float block[kBlockFrames];
    for (int b = 0; b < 10; ++b) engine->render(block);  // the gains settle
  }
  std::vector<float> render(int blocks) {
    std::vector<float> out;
    float block[kBlockFrames];
    for (int b = 0; b < blocks; ++b) {
      engine->render(block);
      out.insert(out.end(), block, block + kBlockFrames);
    }
    return out;
  }
};

}  // namespace

TEST(sistra_mod_hit_lfo_on_level_makes_a_tremolo) {
  ModRig r;
  Clip clip = constantClip(32000, 8000);
  VoiceParams p;
  p.sample = clip.ref();
  p.oneShot = false;
  p.mod.lfoTarget = ModTarget::Level;
  p.mod.lfoDepth = -100;
  p.mod.shape = LfoShape::Square;
  p.mod.trigger = LfoTrigger::Hit;
  p.mod.lfoCentiHz = 1000;
  r.engine->noteOn(0, p, 60, 0, 0, 1);
  const std::vector<float> out = r.render(150);
  // Square: 50ms silent (gain 0), 50ms at double, and so on.
  float lo = 1e9f;
  float hi = 0.0f;
  for (size_t at = 640; at + 320 <= out.size(); at += 320) {
    const float level = rms(&out[at], 320);
    lo = std::min(lo, level);
    hi = std::max(hi, level);
  }
  CHECK(lo < hi * 0.05f);
}

TEST(sistra_mod_tilt_moves_pitch_and_start) {
  ModRig r;
  Clip clip = constantClip(64000, 8000);
  VoiceParams p;
  p.sample = clip.ref();
  p.mod.tiltXTarget = ModTarget::Pitch;
  p.mod.tiltXDepth = 100;  // an octave up at full tilt
  r.engine->noteOn(0, p, 60, 0, 0, 1);
  r.render(50);
  const float level = r.engine->playhead(0);
  r.engine->fadeAll();
  r.render(4);
  r.engine->setMotion(1.0f, 0.0f);
  r.engine->noteOn(0, p, 60, 0, 0, 1);
  r.render(50);
  const float tilted = r.engine->playhead(0);
  // Twice the speed, give or take the block the pitch took to arrive.
  CHECK(tilted > level * 1.9f && tilted < level * 2.05f);

  // Start moves at the hit: tilt Y fully forward is half the sample on.
  r.engine->fadeAll();
  r.render(4);
  VoiceParams q;
  q.sample = clip.ref();
  q.mod.tiltYTarget = ModTarget::Start;
  q.mod.tiltYDepth = 100;
  r.engine->setMotion(0.0f, 1.0f);
  r.engine->noteOn(1, q, 60, 0, 0, 1);
  r.render(1);
  CHECK(r.engine->playhead(1) >= 0.5f);
}

TEST(sistra_mod_tilt_and_filter_envelope_move_the_cutoff) {
  Clip high = sineClip(32000, 6000.0f);
  VoiceParams p;
  p.sample = high.ref();
  p.filter = FilterType::LowPass;
  p.cutoffHz = 8000.0f;
  p.mod.tiltXTarget = ModTarget::Cutoff;
  p.mod.tiltXDepth = 100;
  ModRig a;
  a.engine->noteOn(0, p, 60, 0, 0, 1);
  const std::vector<float> open = a.render(60);
  ModRig b;
  b.engine->setMotion(-1.0f, 0.0f);  // four octaves down, to 500Hz
  b.engine->noteOn(0, p, 60, 0, 0, 1);
  const std::vector<float> closed = b.render(60);
  CHECK(rms(&closed[1600], 1000) < rms(&open[1600], 1000) * 0.1f);

  // A filter envelope: open at the hit, closed by its end.
  VoiceParams e;
  e.sample = high.ref();
  e.oneShot = false;
  e.filter = FilterType::LowPass;
  e.cutoffHz = 400.0f;
  e.mod.fenvAmount = 100;  // four octaves
  e.mod.fenvDecayMs = 100.0f;
  ModRig c;
  c.engine->noteOn(0, e, 60, 0, 0, 1);
  const std::vector<float> swept = c.render(200);
  CHECK(rms(&swept[64], 320) > rms(&swept[6400], 320) * 4.0f);
}

TEST(sistra_mod_shared_lfo_moves_every_hit_together) {
  // Two hits on a track with a free LFO on pitch, started apart, play at the same speed
  // at any moment: the track's LFO, not their own.
  ModRig r;
  Clip clip = constantClip(64000, 8000);
  VoiceParams p;
  p.sample = clip.ref();
  p.mod.lfoTarget = ModTarget::Pitch;
  p.mod.lfoDepth = 50;
  p.mod.trigger = LfoTrigger::Free;
  r.engine->setTrackLfo(0, LfoShape::Ramp, LfoTrigger::Free, 2.0f);
  r.engine->noteOn(0, p, 60, 0, 0, 2);
  r.render(30);
  r.engine->noteOn(0, p, 61, 0, 0, 2);
  const float a0 = r.engine->voice(0).position();
  const float b0 = r.engine->voice(1).position();
  r.render(10);
  const float da = r.engine->voice(0).position() - a0;
  const float db = r.engine->voice(1).position() - b0;
  CHECK(std::fabs(da - db) < da * 0.02f);
  // Without a rate the track's LFO stands still at its last value.
  r.engine->setTrackLfo(0, LfoShape::Ramp, LfoTrigger::Free, 0.0f);
  CHECK(r.engine->activeVoices() == 2);
}

TEST(sistra_drive_and_grit_on_the_mix) {
  Clip clip = sineClip(32000, 220.0f);
  VoiceParams p;
  p.sample = clip.ref();
  p.gain = 0.9f;
  ModRig clean;
  clean.engine->noteOn(0, p, 60, 0, 0, 1);
  const std::vector<float> a = clean.render(40);
  ModRig driven;
  FxParams fx;
  fx.delayReturn = 0.0f;
  fx.reverbReturn = 0.0f;
  fx.master = 1.0f;
  fx.drive = 1.0f;
  driven.engine->setFx(fx);
  driven.engine->noteOn(0, p, 60, 0, 0, 1);
  const std::vector<float> b = driven.render(40);
  // A sine driven hard is nearly square: as loud on average as at its peak.
  auto crest = [](const std::vector<float>& v) {
    float peakValue = 0.0f;
    double sum = 0.0;
    for (size_t i = 640; i < v.size(); ++i) {
      peakValue = std::max(peakValue, std::fabs(v[i]));
      sum += std::fabs(static_cast<double>(v[i]));
    }
    return peakValue / static_cast<float>(sum / static_cast<double>(v.size() - 640));
  };
  CHECK(crest(b) < crest(a) * 0.8f);
  fx.drive = 0.0f;
  fx.grit = 1.0f;
  ModRig gritty;
  gritty.engine->setFx(fx);
  gritty.engine->noteOn(0, p, 60, 0, 0, 1);
  const std::vector<float> c = gritty.render(40);
  int same = 0;
  for (size_t i = 641; i < c.size(); ++i) same += c[i] == c[i - 1] ? 1 : 0;
  CHECK(same > static_cast<int>(c.size() - 640) * 9 / 10);
}
