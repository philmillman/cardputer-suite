// Renders simulator takes and a sequencer demo to WAV files for listening.
//   render_wav guitar <events.txt> <preset 0-15> <out.wav> [holdoff_ms]
//   render_wav sequencer <preset 0-15> <out.wav>
//   render_wav presets
//   render_wav sting <out.wav>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <vector>

#include "seq/sequencer.h"
#include "sistra/engine.h"
#include "synth/guitar_input.h"
#include "synth/sting.h"
#include "synth/synth.h"

#include "fake_pool.h"
#include "sistra_kit.h"

using midi::Event;
using namespace synth;

namespace {

constexpr float kSampleRate = kDefaultSampleRate;
constexpr float kBlockMs = 1000.0f * kBlockSize / kSampleRate;

void put16(FILE* f, uint16_t v) { std::fwrite(&v, 2, 1, f); }
void put32(FILE* f, uint32_t v) { std::fwrite(&v, 4, 1, f); }

bool writeWav(const char* path, const std::vector<int16_t>& samples) {
  FILE* f = std::fopen(path, "wb");
  if (!f) return false;
  const uint32_t bytes = static_cast<uint32_t>(samples.size() * 2);
  const uint32_t rate = static_cast<uint32_t>(kSampleRate);
  std::fwrite("RIFF", 1, 4, f);
  put32(f, 36 + bytes);
  std::fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put16(f, 1);  // PCM
  put16(f, 1);  // mono, as on the ES8311
  put32(f, rate);
  put32(f, rate * 2);
  put16(f, 2);
  put16(f, 16);
  std::fwrite("data", 1, 4, f);
  put32(f, bytes);
  std::fwrite(samples.data(), 2, samples.size(), f);
  std::fclose(f);
  return true;
}

void report(const char* path, const std::vector<int16_t>& samples) {
  double sum = 0.0;
  int peak = 0;
  size_t nearFull = 0;
  for (int16_t s : samples) {
    const int a = std::abs(static_cast<int>(s));
    sum += static_cast<double>(s) * s;
    if (a > peak) peak = a;
    if (a > 32000) ++nearFull;
  }
  const double rms = std::sqrt(sum / static_cast<double>(samples.size())) / 32768.0;
  std::printf("%-40s %5.1fs  rms %6.1f dBFS  peak %6.1f dBFS  near-full %.3f%%\n", path,
              static_cast<double>(samples.size()) / static_cast<double>(kSampleRate),
              20.0 * std::log10(rms + 1e-9), 20.0 * std::log10(peak / 32768.0 + 1e-9),
              100.0 * static_cast<double>(nearFull) / static_cast<double>(samples.size()));
}

struct TimedEvent {
  float ms;
  Event event;
};

int renderGuitar(const char* eventsPath, int preset, const char* wavPath, int holdoffMs) {
  FILE* f = std::fopen(eventsPath, "r");
  if (!f) {
    std::fprintf(stderr, "can't open %s\n", eventsPath);
    return 1;
  }
  std::vector<TimedEvent> events;
  float ms;
  int status, d1, d2;
  while (std::fscanf(f, "%f %d %d %d", &ms, &status, &d1, &d2) == 4) {
    events.push_back({ms, {static_cast<uint8_t>(status), static_cast<uint8_t>(d1),
                           static_cast<uint8_t>(d2)}});
  }
  std::fclose(f);
  if (events.empty()) return 1;

  auto s = std::make_unique<Synth>();
  s->prepare(kSampleRate);
  s->setPreset(factoryPreset(preset));
  GuitarInput input(*s);
  GuitarConfig config;
  config.holdoffMs = static_cast<uint16_t>(holdoffMs);
  input.configure(config);

  const float totalMs = events.back().ms + 5000.0f;  // leave room for tails
  std::vector<int16_t> out;
  size_t next = 0;
  float now = 0.0f;
  int16_t block[kBlockSize];
  // Events land on block boundaries, as they will on the device.
  while (now < totalMs) {
    while (next < events.size() && events[next].ms <= now) input.handle(events[next++].event);
    input.advance(kBlockMs);
    s->renderBlock(block);
    out.insert(out.end(), block, block + kBlockSize);
    now += kBlockMs;
  }
  if (!writeWav(wavPath, out)) return 1;
  report(wavPath, out);
  return 0;
}

// Plays the sequencer through the synth. In the firmware this mode only sends
// MIDI, so this exists purely to hear whether the patterns are right.
class SynthSink : public midi::Sink {
 public:
  explicit SynthSink(Synth& s) : synth_(s) {}
  void send(const Event& e) override {
    if (e.isNoteOn()) {
      synth_.noteOnPoly(e.channel(), e.d1, e.d2);
    } else if (e.isNoteOff()) {
      synth_.noteOff(e.channel(), e.d1);
    }
  }

 private:
  Synth& synth_;
};

void addChord(seq::Project& p, uint8_t track, uint8_t step, std::initializer_list<uint8_t> notes,
              uint8_t gate) {
  for (uint8_t n : notes) p.toggleNote(0, track, step, n);
  p.steps.find(0, track, step)->gate = gate;
}

int renderSequencer(int preset, const char* wavPath) {
  auto project = std::make_unique<seq::Project>();
  project->bpmHundredths = 9000;
  project->lengths[0][0] = 32;
  addChord(*project, 0, 0, {52, 59, 67}, 100);
  addChord(*project, 0, 8, {48, 55, 64}, 100);
  addChord(*project, 0, 16, {55, 62, 71}, 100);
  addChord(*project, 0, 24, {50, 57, 66}, 100);
  project->tracks[0].stepTicks = 24;
  project->tracks[0].arp = {seq::ArpMode::UpDown, 12, 2, 70};
  project->tracks[0].fx.echoRepeats = 2;
  project->tracks[0].fx.echoTicks = 36;
  project->tracks[0].fx.echoDecay = 45;

  auto s = std::make_unique<Synth>();
  s->prepare(kSampleRate);
  s->setPreset(factoryPreset(preset));
  SynthSink sink(*s);
  auto sequencer = std::make_unique<seq::Sequencer>(*project, sink);
  sequencer->start();

  const uint32_t microsPerBlock = 1000000u * kBlockSize / static_cast<uint32_t>(kSampleRate);
  std::vector<int16_t> out;
  int16_t block[kBlockSize];
  const int blocks = static_cast<int>(24.0f * kSampleRate / kBlockSize);
  for (int b = 0; b < blocks; ++b) {
    sequencer->advanceMicros(microsPerBlock);
    s->renderBlock(block);
    out.insert(out.end(), block, block + kBlockSize);
  }
  if (!writeWav(wavPath, out)) return 1;
  report(wavPath, out);
  return 0;
}

}  // namespace

int renderSting(const char* out) {
  auto sting = std::make_unique<StartupSting>();
  sting->prepare(kSampleRate);
  std::vector<int16_t> samples;
  float block[kBlockSize];
  while (sting->render(block)) {
    for (float s : block) samples.push_back(static_cast<int16_t>(s * 32767.0f));
  }
  if (!writeWav(out, samples)) return 1;
  report(out, samples);
  return 0;
}

// Sistra Cardputer's engine playing the made-up kit: a two-bar beat with a choked hat,
// a ratchet, a pad held under it and a bell into the delay and reverb. Until the sampler's
// own sequencer exists, the hits are placed by hand, each on its exact frame.
int renderSistra(const char* wavPath) {
  RamPoolStorage flash(4 * 1024 * 1024);
  sistra::Pool pool(flash);
  pool.mount();
  sistra_kit::fillPool(pool);
  auto engine = std::make_unique<sistra::Engine>();
  engine->prepare();
  for (int t = 0; t < sistra::kTracks; ++t) engine->setTrackGain(t, 0.8f);
  sistra::FxParams fx;
  fx.delayFrames = 32000.0f * 60.0f / 100.0f * 0.75f;  // dotted eighth at 100 BPM
  fx.delayFeedback = 0.45f;
  engine->setFx(fx);

  auto sample = [&](const char* name) {
    sistra::SampleRef r;
    const int i = pool.findByHash(sistra::hashText(name));
    if (i < 0) return r;
    r.data = pool.frames(i);
    r.frames = pool.entry(i).frames;
    r.rate = pool.entry(i).rate;
    return r;
  };
  struct Hit {
    int step;  // sixteenths
    int track;
    float gain;
  };
  std::vector<Hit> hits;
  for (int bar = 0; bar < 4; ++bar) {
    const int b = bar * 16;
    for (int s : {0, 7, 10}) hits.push_back({b + s, 0, 1.0f});
    for (int s : {4, 12}) hits.push_back({b + s, 1, 0.9f});
    for (int s = 0; s < 16; s += 2) hits.push_back({b + s, 2, s % 4 ? 0.5f : 0.8f});
    hits.push_back({b + 14, 3, 0.6f});  // open hat, choked by the next closed one
    if (bar % 2 == 1) {
      hits.push_back({b + 15, 1, 0.4f});  // a little roll
    }
  }
  const float bpm = 100.0f;
  const double framesPerStep = 32000.0 * 60.0 / static_cast<double>(bpm) / 4.0;
  const int totalFrames = static_cast<int>(framesPerStep * 64) + 32000 * 2;
  std::vector<int16_t> out;
  out.reserve(static_cast<size_t>(totalFrames));
  uint64_t frame = 0;
  size_t next = 0;
  std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.step < b.step; });
  bool padOn = false;
  bool bellOn = false;
  while (static_cast<int>(frame) < totalFrames) {
    const uint64_t blockEnd = frame + sistra::kBlockFrames;
    while (next < hits.size()) {
      const uint64_t at = static_cast<uint64_t>(hits[next].step * framesPerStep);
      if (at >= blockEnd) break;
      const Hit& h = hits[next++];
      sistra::VoiceParams p;
      static const char* names[] = {"kick.wav", "snare.wav", "hat closed.wav", "hat open.wav"};
      p.sample = sample(names[h.track]);
      p.gain = h.gain;
      p.reverbSend = h.track == 1 ? 0.25f : 0.0f;
      const int group = h.track >= 2 ? 1 : 0;
      engine->noteOn(h.track, p, 60, static_cast<int>(at - frame), group, 1);
    }
    if (!padOn) {
      padOn = true;
      sistra::VoiceParams p;
      p.sample = sample("pad.wav");
      p.loopMode = sistra::LoopMode::PingPong;
      p.loop = 0.4f;
      p.attackMs = 600.0f;
      p.releaseMs = 1500.0f;
      p.filter = sistra::FilterType::LowPass;
      p.cutoffHz = 1800.0f;
      p.resonance = 0.3f;
      p.gain = 0.5f;
      p.reverbSend = 0.6f;
      engine->noteOn(4, p, 60, 0, 0, 4);
    }
    if (padOn && frame >= static_cast<uint64_t>(framesPerStep * 60) &&
        frame < static_cast<uint64_t>(framesPerStep * 60) + sistra::kBlockFrames) {
      engine->noteOff(4, 60, 0);
    }
    if (!bellOn && frame >= static_cast<uint64_t>(framesPerStep * 32)) {
      bellOn = true;
      sistra::VoiceParams p;
      p.sample = sample("bell.wav");
      p.pitch = 0.5f;
      p.reverse = true;
      p.gain = 0.4f;
      p.delaySend = 0.7f;
      p.reverbSend = 0.5f;
      engine->noteOn(5, p, 60, 0, 0, 1);
    }
    int16_t block[sistra::kBlockFrames];
    engine->render(block);
    out.insert(out.end(), block, block + sistra::kBlockFrames);
    frame = blockEnd;
  }
  if (!writeWav(wavPath, out)) return 1;
  std::printf("wrote %s\n", wavPath);
  return 0;
}

int main(int argc, char** argv) {
  const auto usage = [] {
    std::fprintf(stderr,
                 "render_wav guitar <events.txt> <preset> <out.wav> [holdoff_ms]\n"
                 "render_wav sequencer <preset> <out.wav>\n"
                 "render_wav presets\n"
                 "render_wav sting <out.wav>\n"
                 "render_wav sistra <out.wav>\n");
    return 2;
  };
  if (argc < 2) return usage();
  const std::string_view mode = argv[1];
  if (mode == "presets") {
    for (int i = 0; i < kFactoryPresets; ++i) std::printf("%d %s\n", i, factoryPreset(i).name);
    return 0;
  }
  if (mode == "guitar" && argc >= 5) {
    return renderGuitar(argv[2], std::atoi(argv[3]), argv[4], argc > 5 ? std::atoi(argv[5]) : 0);
  }
  if (mode == "sting" && argc == 3) return renderSting(argv[2]);
  if (mode == "sistra" && argc == 3) return renderSistra(argv[2]);
  if (mode == "sequencer" && argc == 4) {
    return renderSequencer(std::atoi(argv[2]), argv[3]);
  }
  return usage();
}
