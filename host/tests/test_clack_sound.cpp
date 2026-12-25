// Clackputer's sound: the built-in samples, the kits, voices and effects.
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../tools/clack_bank.h"
#include "clack/effects.h"
#include "clack/engine.h"
#include "clack/kits.h"
#include "clack/samples.h"
#include "clack/voice.h"
#include "test.h"

using namespace clack;

namespace {

const char* const kSoundNames[] = {
    "asus-kbd-hard", "asus-kbd-medium", "asus-kbd-soft", "asus-kbd-space", "asus-mouse",
    "camera-latch", "carson-microflip", "ergo-mx", "guitar-toggle-off", "guitar-toggle-on",
    "halo-hard", "halo-shift", "halo-soft", "halo-space", "heated-blanket", "hi75-hard",
    "hi75-knob", "hi75-medium", "hi75-soft", "hi75-space", "iidx", "kvm-switch",
    "led-blacklight", "lock-closed", "lock-open", "low-thumps", "mx-master-3", "popper-dice",
    "popper-empty", "ps5-clicky", "ps5-double", "ps5-dull", "ps5-paddle", "ps5-snappy",
    "raddy-high", "raddy-low", "raddy-medium", "rival-3", "rival-3-middle", "sd-clicky",
    "sd-distorted", "sd-metallic", "sd-resonant", "sd-squelchy", "sd-standard", "synth-off",
    "synth-on", "tonal-off", "tonal-on", "treadmill-flinty", "treadmill-pitched",
    "treadmill-sharp", "uhk-medium", "uhk-soft", "uhk-space"};
static_assert(sizeof(kSoundNames) / sizeof(kSoundNames[0]) == kSoundCount, "a name each");

}  // namespace

TEST(clack_the_sample_file_has_every_sound_the_kits_name) {
  const SampleBank& bank = clackBank();
  CHECK(bank.ready());
  CHECK_EQ(bank.count(), kSoundCount);
  for (int i = 0; i < kSoundCount; ++i) {
    CHECK(std::strcmp(bank.name(i), kSoundNames[i]) == 0);
    CHECK(bank.takes(i) >= 4 && bank.takes(i) <= 8);
    for (int t = 0; t < bank.takes(i); ++t) {
      for (const Take& take : {bank.press(i, t), bank.release(i, t)}) {
        CHECK(take.frames >= 64 && take.frames <= 26000);
        // Starts and ends quietly, so nothing clicks, and isn't silent in between.
        CHECK(std::abs(take.data[0]) < 400);
        CHECK(std::abs(take.data[take.frames - 1]) < 400);
        int peak = 0;
        for (uint32_t n = 0; n < take.frames; ++n) peak = std::max(peak, std::abs(take.data[n]));
        CHECK(peak > 1000);
      }
    }
  }
  CHECK(bank.press(-1, 0).data == nullptr);
  CHECK(bank.press(0, 99).data == nullptr);
  CHECK(bank.release(kSoundCount, 0).data == nullptr);
}

TEST(clack_a_damaged_sample_file_is_refused) {
  const std::vector<uint32_t>& good = clackSampleFile();
  CHECK(!good.empty());
  // The header, the index and a little sound.
  std::vector<uint32_t> file(good.begin(), good.begin() + 4000);
  const auto attach = [](const std::vector<uint32_t>& f, uint32_t size) {
    SampleBank b;
    return b.attach(reinterpret_cast<const uint8_t*>(f.data()), size);
  };
  CHECK(!attach(file, static_cast<uint32_t>(file.size() * 4)));  // cut short
  CHECK(!attach(good, 8));
  std::vector<uint32_t> bad = good;
  const uint32_t size = static_cast<uint32_t>(good.size() * 4);
  CHECK(attach(bad, size));
  bad[0] ^= 1;  // the magic
  CHECK(!attach(bad, size));
  bad = good;
  bad[4 + 55 * 6] = size;  // the first take starts past the end
  CHECK(!attach(bad, size));
  bad = good;
  bad[4 + 55 * 6 + 1] = 0x7FFFFFFF;  // and is far too long
  CHECK(!attach(bad, size));
}

TEST(clack_every_sound_is_on_some_kit) {
  bool used[kSoundCount] = {};
  for (int k = 0; k < kKits; ++k) {
    CHECK(kit(k).name[0] != '\0');
    for (int p = 0; p < kPads; ++p) {
      CHECK(kit(k).pads[p].sound < kSoundCount);
      CHECK(std::abs(kit(k).pads[p].semitones) <= 12);
      used[kit(k).pads[p].sound] = true;
      for (int q = 0; q < p; ++q) {
        CHECK(kit(k).pads[p].sound != kit(k).pads[q].sound ||
              kit(k).pads[p].semitones != kit(k).pads[q].semitones);
      }
    }
  }
  for (int i = 0; i < kSoundCount; ++i) {
    if (!used[i]) std::printf("  %s is on no kit\n", kSoundNames[i]);
    CHECK(used[i]);
  }
}

TEST(clack_pads_run_low_to_high_up_the_keyboard) {
  CHECK_EQ(padForKey('q'), 0);
  CHECK_EQ(padForKey('m'), 25);
  CHECK_EQ(padForKey('1'), -1);
  CHECK_EQ(padRank(padForKey('z')), 0);
  CHECK_EQ(padRank(padForKey('a')), 7);
  CHECK_EQ(padRank(padForKey('q')), 16);
  CHECK_EQ(padRank(padForKey('p')), 25);
  for (int r = 0; r < kPads; ++r) CHECK_EQ(padRank(padAtRank(r)), r);
}

TEST(clack_a_voice_plays_its_take_from_its_offset_and_stops) {
  std::vector<int16_t> data(200, 16384);
  Voice v;
  v.start({data.data(), 200}, 1.0f, 1.0f, 3, 10, 7);
  CHECK_EQ(v.bus(), 3);
  std::vector<float> out(kBlockFrames * 5, 0.0f);
  int blocks = 0;
  while (v.active()) v.render(&out[static_cast<size_t>(kBlockFrames * blocks++)]);
  CHECK(out[9] == 0.0f);
  CHECK(std::fabs(out[10] - 0.5f) < 1e-4f);
  CHECK(std::fabs(out[208] - 0.5f) < 1e-4f);  // 199 frames, since it reads one ahead
  CHECK(out[209] == 0.0f);
  // Twice the speed takes half as long.
  v.start({data.data(), 200}, 2.0f, 1.0f, 0, 0, 0);
  out.assign(out.size(), 0.0f);
  blocks = 0;
  while (v.active()) v.render(&out[static_cast<size_t>(kBlockFrames * blocks++)]);
  CHECK(out[99] > 0.4f);
  CHECK(out[100] == 0.0f);
  // Faded, it's gone by the end of the block, without a jump.
  v.start({data.data(), 200}, 0.25f, 1.0f, 0, 0, 0);
  out.assign(out.size(), 0.0f);
  v.render(out.data());
  v.fade();
  v.render(&out[kBlockFrames]);
  CHECK(!v.active());
  for (int n = 1; n < kBlockFrames * 2; ++n) {
    CHECK(std::fabs(out[static_cast<size_t>(n)] - out[static_cast<size_t>(n - 1)]) < 0.02f);
  }
}

// ---- Effects and the engine ----

namespace {

float level(const std::vector<float>& x, size_t from, size_t to) {
  double sum = 0.0;
  for (size_t n = from; n < to; ++n) sum += static_cast<double>(x[n]) * static_cast<double>(x[n]);
  return static_cast<float>(std::sqrt(sum / static_cast<double>(to - from)));
}

// How strongly `x` holds `hz`, over a window.
float tone(const std::vector<float>& x, float hz) {
  double re = 0.0, im = 0.0;
  for (size_t n = 0; n < x.size(); ++n) {
    const double a = 6.283185307 * static_cast<double>(hz) * static_cast<double>(n) / kSampleRate;
    const double w = 0.5 - 0.5 * std::cos(6.283185307 * static_cast<double>(n) / static_cast<double>(x.size()));
    re += static_cast<double>(x[n]) * w * std::cos(a);
    im += static_cast<double>(x[n]) * w * std::sin(a);
  }
  return static_cast<float>(std::sqrt(re * re + im * im));
}

}  // namespace

TEST(clack_the_resonator_rings_at_its_note) {
  for (int note : {36, 43, 48, 57, 60, 72, 84}) {
    const float hz = 440.0f * speedForSemitones(static_cast<float>(note - 69));
    Resonator r;
    r.set(hz, 0.7f);
    std::vector<float> out(kBlockFrames * 500, 0.0f);
    out[0] = 0.9f;
    for (size_t b = 0; b < 500; ++b) r.process(&out[b * kBlockFrames], 1.0f);
    // The loudest of the pitches around its note, to a hundredth of a semitone.
    float best = 0.0f, bestCents = 0.0f;
    for (float cents = -60.0f; cents <= 60.0f; cents += 2.0f) {
      const float t = tone(out, hz * speedForSemitones(cents * 0.01f));
      if (t > best) {
        best = t;
        bestCents = cents;
      }
    }
    if (std::fabs(bestCents) > 12.0f) std::printf("  note %d is %.0f cents out\n", note, static_cast<double>(bestCents));
    CHECK(std::fabs(bestCents) <= 12.0f);
  }
  // It dies away: longer ringing takes longer, and either way it ends in silence.
  Resonator shorter, longer;
  shorter.set(130.8f, 0.2f);
  longer.set(130.8f, 0.8f);
  std::vector<float> a(kSampleRate * 10 / kBlockFrames * kBlockFrames, 0.0f), b = a;
  a[0] = b[0] = 0.9f;
  for (size_t n = 0; n < a.size(); n += kBlockFrames) {
    shorter.process(&a[n], 1.0f);
    longer.process(&b[n], 1.0f);
  }
  CHECK(level(b, 16000, 20000) > level(a, 16000, 20000) * 4.0f);
  CHECK(level(b, a.size() - 4000, a.size()) == 0.0f);
}

TEST(clack_the_filter_does_what_it_says_and_stays_steady) {
  const auto through = [](FilterKind kind, float hz) {
    Filter f;
    f.set(kind, 1000.0f, 0.2f);
    std::vector<float> x(kBlockFrames * 100);
    for (size_t n = 0; n < x.size(); ++n) x[n] = std::sin(6.2831853f * hz * static_cast<float>(n) / 32000.0f);
    for (size_t n = 0; n < x.size(); n += kBlockFrames) f.process(&x[n]);
    return level(x, 3200, 6400) / 0.7071f;
  };
  CHECK(through(FilterKind::Low, 100.0f) > 0.9f);
  CHECK(through(FilterKind::Low, 8000.0f) < 0.05f);
  CHECK(through(FilterKind::High, 8000.0f) > 0.9f);
  CHECK(through(FilterKind::High, 100.0f) < 0.05f);
  CHECK(through(FilterKind::Band, 1000.0f) > 0.9f);
  CHECK(through(FilterKind::Band, 60.0f) < 0.2f);
  CHECK(through(FilterKind::Off, 5000.0f) > 0.99f);
  Filter f;
  uint32_t random = 9;
  std::vector<float> x(kBlockFrames);
  for (int b = 0; b < 4000; ++b) {
    f.set(static_cast<FilterKind>(1 + nextRandom(random) % 3), 60.0f + 16000.0f * randomUnit(random), 1.0f);
    for (float& s : x) s = randomUnit(random) * 2.0f - 1.0f;
    f.process(x.data());
    for (float s : x) CHECK(std::isfinite(s) && std::fabs(s) < 60.0f);
  }
}

TEST(clack_punch_ins_play_the_last_moments_and_let_go_cleanly) {
  for (Punch p : {Punch::Stutter, Punch::TapeStop, Punch::Reverse, Punch::HalfSpeed}) {
    // Not a whole number of the tone's cycles, or a stutter would sound like the tone.
    constexpr int kSlice = 7900;
    PunchIn punch;
    punch.clear();
    const auto in = [](size_t n) {
      return 0.5f * std::sin(6.2831853f * 220.0f * static_cast<float>(n) / 32000.0f);
    };
    std::vector<float> x(kBlockFrames * 1500);
    for (size_t n = 0; n < x.size(); ++n) x[n] = in(n);
    for (size_t b = 0; b < 1500; ++b) {
      if (b == 500) punch.set(p, kSlice);
      if (b == 1000) punch.set(Punch::None, kSlice);
      punch.process(&x[b * kBlockFrames]);
    }
    for (size_t n = 0; n < 500 * kBlockFrames; ++n) CHECK(x[n] == in(n));
    // Back to what's going in a block after it's let go.
    for (size_t n = 1002 * kBlockFrames; n < x.size(); ++n) CHECK(std::fabs(x[n] - in(n)) < 1e-6f);
    // It changed the sound, without a step anywhere. A 0.5 sine at 220Hz moves 0.022 a frame.
    float different = 0.0f;
    for (size_t n = 501 * kBlockFrames; n < 1000 * kBlockFrames; ++n) different += std::fabs(x[n] - in(n));
    CHECK(different > 1000.0f);
    for (size_t n = 1; n < x.size(); ++n) CHECK(std::fabs(x[n] - x[n - 1]) < 0.07f);
    if (p == Punch::TapeStop) CHECK(level(x, 900 * kBlockFrames, 990 * kBlockFrames) == 0.0f);
    if (p == Punch::Stutter) {
      // The same slice each time.
      const size_t a = 700 * kBlockFrames;
      for (size_t n = a; n < a + kSlice; ++n) CHECK(std::fabs(x[n] - x[n + kSlice]) < 0.001f);
    }
  }
}

TEST(clack_the_engine_never_clips_past_full_scale_or_runs_away) {
  Params params;
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  const SampleBank& bank = clackBank();
  // Every loop with everything up.
  for (int l = 0; l < kLoops; ++l) {
    params.set(l, LoopParam::Level, 100);
    params.set(l, LoopParam::Drive, l * 14);
    params.set(l, LoopParam::Grit, 100 - l * 14);
    params.set(l, LoopParam::Filter, l % 4);
    params.set(l, LoopParam::Resonance, 100);
    params.set(l, LoopParam::Ring, 100);
    params.set(l, LoopParam::RingDecay, 100);
    params.set(l, LoopParam::Echo, 100);
    params.set(l, LoopParam::Reverb, 100);
  }
  params.set(SongParam::Level, 100);
  params.set(SongParam::EchoRepeats, 100);
  params.set(SongParam::ReverbDecay, 100);
  for (int l = 0; l < kLoops; ++l) engine->setLoop(l, params);
  engine->setMaster(params, 16000.0f, 0.0f);
  uint32_t random = 4;
  float out[kBlockFrames];
  for (int b = 0; b < 5000; ++b) {
    if (b % 6 == 0) {
      const int sound = static_cast<int>(nextRandom(random) % kSoundCount);
      engine->play(static_cast<int>(nextRandom(random) % kLoops), bank.press(sound, 0),
                   0.5f + 2.0f * randomUnit(random), 1.0f, static_cast<int>(nextRandom(random) % 64));
    }
    engine->render(out);
    for (float s : out) CHECK(std::isfinite(s) && std::fabs(s) <= 1.0f);
    CHECK(engine->activeVoices() <= Engine::kVoices + 4);
  }
  engine->clear();
  engine->render(out);
  for (float s : out) CHECK(s == 0.0f);
}

TEST(clack_a_plain_loop_comes_out_as_it_went_in) {
  // No effects and unity volumes: a quiet take is the voice's own, to the bit.
  Params params;
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  for (int l = 0; l < kLoops; ++l) engine->setLoop(l, params);
  engine->setMaster(params, 16000.0f, 0.0f);
  float out[kBlockFrames];
  for (int b = 0; b < 4; ++b) engine->render(out);
  const Take take = clackBank().press(Hi75Space, 0);
  engine->play(2, take, 1.0f, 0.5f, 5);
  Voice v;
  v.start(take, 1.0f, 0.5f, 0, 5, 0);
  while (v.active()) {
    float alone[kBlockFrames] = {};
    v.render(alone);
    engine->render(out);
    for (int n = 0; n < kBlockFrames; ++n) CHECK(std::fabs(out[n] - alone[n]) < 1e-5f);
  }
}
