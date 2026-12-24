// Clackputer's sound: the built-in samples, the kits, voices and effects.
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../tools/clack_bank.h"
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
