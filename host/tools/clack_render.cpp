// Renders Clackputer to WAV files for listening.
//   clack_render kits <folder>    each kit's 26 pads, low to high, press then release
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "clack/kits.h"
#include "clack/voice.h"
#include "clack_bank.h"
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

}  // namespace

int main(int argc, char** argv) {
  const std::string_view mode = argc > 1 ? argv[1] : "";
  if (mode == "kits" && argc == 3) return renderKits(argv[2]);
  std::printf("clack_render kits <folder>\n");
  return 1;
}
