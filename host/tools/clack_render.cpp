// Renders Clackputer to WAV files for listening.
//   clack_render kits <folder>    each kit's 26 pads, low to high, press then release
//   clack_render demo <file>      a song built up from the keys, loop by loop
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "clack/kits.h"
#include "clack/voice.h"
#include "clack_bank.h"
#include "clack_rig.h"
#include "wav_writer.h"

namespace {

using namespace clack;

void add(std::vector<float>& out, int at, const Take& take, float semitones) {
  Voice voice;
  voice.start(take, speedForSemitones(semitones), 0.8f, 0, 0, 0);
  while (voice.active()) {
    if (out.size() < static_cast<size_t>(at + kBlockFrames)) out.resize(static_cast<size_t>(at + kBlockFrames));
    voice.render(out.data() + at);
    at += kBlockFrames;
  }
}

int renderKits(const std::string& folder) {
  const SampleBank& bank = clackBank();
  if (!bank.ready()) return 1;
  for (int k = 0; k < kKits; ++k) {
    std::vector<float> mix;
    for (int rank = 0; rank < kPads; ++rank) {
      const KitPad& pad = kit(k).pads[padAtRank(rank)];
      // Twice each, with different takes, a press and then its release.
      for (int hit = 0; hit < 2; ++hit) {
        const int at = (rank * 2 + hit) * 12800 / kBlockFrames * kBlockFrames;
        const int take = hit % bank.takes(pad.sound);
        add(mix, at, bank.press(pad.sound, take), pad.semitones);
        add(mix, at + 5120, bank.release(pad.sound, take), pad.semitones);
      }
    }
    std::vector<int16_t> out;
    for (float s : mix) out.push_back(static_cast<int16_t>(s * 32000.0f));
    std::string name = kit(k).name;
    for (char& c : name) c = c == ' ' ? '-' : c;
    const std::string path = folder + "/clack_kit_" + name + ".wav";
    if (!writeWav32k(path.c_str(), out)) return 1;
    std::printf("%s  %.1fs\n", path.c_str(), static_cast<double>(out.size()) / kSampleRate);
  }
  return 0;
}

// Someone playing: every sound comes from a key, a little off the beat as fingers are.
struct Player {
  ClackRig rig;
  uint32_t random = 20;
  int64_t beat = 16696;  // 115 BPM
  int64_t start = 8000;

  int64_t at(double beats) const { return start + static_cast<int64_t>(beats * static_cast<double>(beat)); }
  // `pattern` is a key for each step, with a space for a rest and a capital for an accent.
  void play(double from, double step, std::string_view pattern) {
    for (size_t i = 0; i < pattern.size(); ++i) {
      const char c = pattern[i];
      if (c == ' ') continue;
      const bool accent = c >= 'A' && c <= 'Z';
      const int64_t loose = static_cast<int64_t>(nextRandom(random) % 500);
      rig.hit(at(from + static_cast<double>(i) * step) + loose, accent ? static_cast<char>(c + 32) : c,
              1500 + loose, accent ? kAccentVelocity : kPlainVelocity);
    }
  }
  void set(int loop, LoopParam p, int v) { rig.params.set(loop, p, v); }
  void set(SongParam p, int v) { rig.params.set(p, v); }
};

int renderDemo(const std::string& path) {
  if (!clackBank().ready()) return 1;
  auto player = std::make_unique<Player>();
  Player& p = *player;
  ClackRig& r = p.rig;
  r.keepAudio = true;
  p.set(SongParam::Humanize, 25);

  // Low thumps, eight beats, which set the tempo.
  p.set(0, LoopParam::Kit, 1);
  p.set(0, LoopParam::Drive, 25);
  r.tap(p.at(-0.4), 0);
  p.play(0, 0.5, "Z  z Z  zZ  zZ x");
  r.tap(p.at(8), 0);

  // Ticks over it, quantized, with an echo.
  p.set(SongParam::Quantize, 1);
  p.set(1, LoopParam::Kit, 2);
  p.set(1, LoopParam::Echo, 30);
  p.set(1, LoopParam::Level, 60);
  r.tap(p.at(11.6), 1);
  p.play(12, 0.5, "qwQw rQw");
  r.tap(p.at(16), 1);

  // A latch on the backbeat, through a reverb.
  p.set(2, LoopParam::Kit, 3);
  p.set(2, LoopParam::Reverb, 45);
  r.tap(p.at(19.6), 2);
  p.play(20, 0.5, "  A   S ");
  r.tap(p.at(24), 2);

  // Bells: the resonator, with a loop that goes there and back.
  p.set(3, LoopParam::Kit, 4);
  p.set(3, LoopParam::Ring, 60);
  p.set(3, LoopParam::RingNote, 60);
  p.set(3, LoopParam::Echo, 45);
  p.set(3, LoopParam::Level, 60);
  p.set(3, LoopParam::Direction, static_cast<int>(Direction::PingPong));
  r.tap(p.at(27.6), 3);
  p.play(28, 0.5, "g  j  k  h  l   ");
  r.tap(p.at(36), 3);

  // Dice that only turn up sometimes, with a roll at the end of the turn.
  p.set(4, LoopParam::Kit, 5);
  p.set(4, LoopParam::Chance, 60);
  p.set(4, LoopParam::Level, 60);
  r.tap(p.at(39.6), 4);
  p.play(40, 0.5, "t y  u t");
  r.send(p.at(47), Command::RollOn, padForKey('p'), static_cast<int>(Roll::ThirtySeconds));
  r.send(p.at(47.9), Command::PadOff, padForKey('p'));
  r.tap(p.at(48), 4);

  // Then the held effects, a filter sweep and an end.
  r.send(p.at(55), Command::PunchOn, static_cast<int>(Punch::Stutter));
  r.send(p.at(56), Command::PunchOff, static_cast<int>(Punch::Stutter));
  r.send(p.at(62), Command::PunchOn, static_cast<int>(Punch::Reverse));
  r.send(p.at(64), Command::PunchOff, static_cast<int>(Punch::Reverse));
  for (int i = 0; i <= 80; ++i) {
    r.until(p.at(64 + i * 0.1));
    p.set(SongParam::Sweep, i < 60 ? i * 80 / 60 : (80 - i) * 4);
  }
  r.send(p.at(78), Command::PunchOn, static_cast<int>(Punch::TapeStop));
  r.until(p.at(80));
  r.send(p.at(80), Command::PlayStop);
  r.send(p.at(80.2), Command::PunchOff, static_cast<int>(Punch::TapeStop));
  r.until(p.at(83));

  if (!writeWav32k(path.c_str(), r.out)) return 1;
  std::printf("%s  %.1fs, %d hits, %.1f BPM\n", path.c_str(), static_cast<double>(r.out.size()) / kSampleRate,
              r.looper.hitCount(), static_cast<double>(r.params.get(SongParam::Tempo)) / 100.0);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string_view mode = argc > 1 ? argv[1] : "";
  if (mode == "kits" && argc == 3) return renderKits(argv[2]);
  if (mode == "demo" && argc == 3) return renderDemo(argv[2]);
  std::printf("clack_render kits <folder>\nclack_render demo <file>\n");
  return 1;
}
