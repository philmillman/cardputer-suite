// Makes the demo projects the SD card page puts on a card, with each firmware's own
// encoder, so they always match the formats the boards read:
//
//   make_demos <demos folder> <renders folder>
//
// writes <demos>/baymud/projects/Bay Mud demo.mud and <demos>/sistra/projects/demo.sis,
// and renders both, played by the firmwares' own synth and sampler, to WAVs in the renders
// folder for listening. The Sistra demo's samples are read from <demos>/samples/demo, as
// tools/make_demo_samples.py leaves them.
//
// It also writes stress.sis, stress-nofilter.sis and stress-adpcm.sis (stress.sis with its
// samples kept as ADPCM) to the renders folder, for measuring Sistra's CPU on a board: the
// demo's samples on all 16 tracks, keeping every voice busy.
// They aren't demos, so they stay out of <demos>. Copy one to /sistra/projects on a card
// that has the demo's samples, open it, play, and read the System page.
//
//   make_demos <demos folder> <renders folder> adpcm
//
// only renders the Sistra demo from 16-bit and from IMA ADPCM samples, coded with and
// without look-ahead, to hear the difference (make adpcm).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "seq/project.h"
#include "seq/project_io.h"
#include "seq/sequencer.h"
#include "sistra/backend.h"
#include "sistra/engine.h"
#include "sistra/import.h"
#include "sistra/player.h"
#include "sistra/pool.h"
#include "sistra/project.h"
#include "sistra/project_io.h"
#include "synth/patch.h"
#include "synth/synth.h"
#include "ui/seq_mode.h"

#include "fake_pool.h"
#include "fake_seq.h"
#include "ima_adpcm.h"

namespace {

// ---- Files

bool writeFile(const std::string& path, const uint8_t* data, size_t size) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) {
    std::fprintf(stderr, "can't write %s\n", path.c_str());
    return false;
  }
  const bool ok = std::fwrite(data, 1, size, f) == size;
  return std::fclose(f) == 0 && ok;
}

void put16(std::vector<uint8_t>& v, uint16_t x) {
  v.push_back(static_cast<uint8_t>(x));
  v.push_back(static_cast<uint8_t>(x >> 8));
}

void put32(std::vector<uint8_t>& v, uint32_t x) {
  put16(v, static_cast<uint16_t>(x));
  put16(v, static_cast<uint16_t>(x >> 16));
}

bool writeWav(const std::string& path, const std::vector<int16_t>& samples, uint32_t rate) {
  std::vector<uint8_t> out;
  const uint32_t bytes = static_cast<uint32_t>(samples.size() * 2);
  for (char c : std::string("RIFF")) out.push_back(static_cast<uint8_t>(c));
  put32(out, 36 + bytes);
  for (char c : std::string("WAVEfmt ")) out.push_back(static_cast<uint8_t>(c));
  put32(out, 16);
  put16(out, 1);
  put16(out, 1);
  put32(out, rate);
  put32(out, rate * 2);
  put16(out, 2);
  put16(out, 16);
  for (char c : std::string("data")) out.push_back(static_cast<uint8_t>(c));
  put32(out, bytes);
  for (int16_t s : samples) put16(out, static_cast<uint16_t>(s));
  if (!writeFile(path, out.data(), out.size())) return false;
  int peak = 0;
  for (int16_t s : samples) peak = std::max(peak, std::abs(static_cast<int>(s)));
  std::printf("wrote %s: %.1fs, peak %.2f\n", path.c_str(),
              static_cast<double>(samples.size()) / rate, peak / 32768.0);
  return true;
}

// ---- Bay Mud

constexpr int kBar = seq::kPpqn * 4;

// A step with these notes, at this gate and velocity.
void put(seq::Project& p, int pattern, int track, int step, std::initializer_list<int> notes,
         int gate = 75, int velocity = 100) {
  for (int n : notes) {
    p.addNote(static_cast<uint8_t>(pattern), static_cast<uint8_t>(track),
              static_cast<uint8_t>(step), static_cast<uint8_t>(n));
  }
  seq::Step* s = p.steps.find(static_cast<uint8_t>(pattern), static_cast<uint8_t>(track),
                              static_cast<uint8_t>(step));
  s->gate = static_cast<uint8_t>(gate);
  s->velocity = static_cast<uint8_t>(velocity);
}

void synthTrack(seq::Track& t, int channel, int preset, int voices, int level) {
  t.profile = ui::kOutputSynth;
  t.channel = static_cast<uint8_t>(channel);
  t.synthPreset = static_cast<uint8_t>(preset);
  t.synthVoices = static_cast<uint8_t>(voices);
  t.synthLevel = static_cast<uint8_t>(level);
}

// "Bay Mud demo": D minor at 92 BPM, all on the internal synth's six voices. A Round Bass
// line, a Solina Dust pad a bar a chord, and Bell Tine arpeggiating the same chords an
// octave up into an echo. Two two-bar patterns, chained A A B B.
void makeBayMud(seq::Project& p) {
  p.reset();
  p.bpmHundredths = 9200;
  p.internalPreset = 3;  // Glass Fog's effects, shared by every track
  enum { kBass, kPad, kBell };
  synthTrack(p.tracks[kBass], 0, 9, 1, 100);  // Round Bass
  synthTrack(p.tracks[kPad], 1, 2, 3, 70);    // Solina Dust
  synthTrack(p.tracks[kBell], 2, 6, 2, 60);   // Bell Tine

  // The pad and the bells move in half notes, so a chord lasts a bar with two steps.
  for (int track : {kPad, kBell}) p.tracks[track].stepTicks = seq::kPpqn * 2;
  seq::Track& bell = p.tracks[kBell];
  bell.arp = {seq::ArpMode::UpDown, seq::kPpqn / 2, 2, 45};  // eighths, over two octaves
  bell.fx.echoRepeats = 2;
  bell.fx.echoTicks = seq::kPpqn * 3 / 4;  // a dotted eighth
  bell.fx.echoDecay = 45;
  bell.fx.humanizeVelocity = 12;

  for (int pattern = 0; pattern < 2; ++pattern) {
    p.patternTicks[pattern] = static_cast<uint16_t>(2 * kBar);
    p.lengths[pattern][kBass] = 32;
    p.lengths[pattern][kPad] = 4;
    p.lengths[pattern][kBell] = 4;
  }

  // A: Dm, then C.
  const int a[][3] = {{53, 57, 62}, {52, 55, 60}};
  // B: Bb, then A.
  const int b[][3] = {{50, 53, 58}, {49, 52, 57}};
  for (int bar = 0; bar < 2; ++bar) {
    put(p, 0, kPad, bar * 2, {a[bar][0], a[bar][1], a[bar][2]}, 200, 80);
    put(p, 1, kPad, bar * 2, {b[bar][0], b[bar][1], b[bar][2]}, 200, 80);
    put(p, 0, kBell, bar * 2, {a[bar][0] + 12, a[bar][1] + 12, a[bar][2] + 12}, 200, 90);
    put(p, 1, kBell, bar * 2, {b[bar][0] + 12, b[bar][1] + 12, b[bar][2] + 12}, 200, 90);
  }

  // The bass: a root on the one, a push before the three, and a walk back.
  struct Hit {
    int step, note, gate, velocity;
  };
  const Hit bassA[] = {{0, 38, 70, 110},  {3, 38, 40, 80},   {6, 45, 60, 95},  {8, 48, 60, 100},
                       {10, 45, 40, 80},  {12, 41, 70, 100}, {14, 43, 40, 85}, {16, 36, 70, 110},
                       {19, 36, 40, 80},  {22, 43, 60, 95},  {24, 48, 60, 100}, {26, 43, 40, 80},
                       {28, 40, 70, 100}, {30, 43, 40, 85}};
  const Hit bassB[] = {{0, 34, 70, 110},  {3, 34, 40, 80},   {6, 41, 60, 95},  {8, 46, 60, 100},
                       {10, 41, 40, 80},  {12, 38, 70, 100}, {14, 41, 40, 85}, {16, 33, 70, 110},
                       {19, 33, 40, 80},  {22, 40, 60, 95},  {24, 45, 60, 100}, {26, 40, 40, 80},
                       {28, 37, 70, 100}, {30, 40, 40, 85}};
  for (const Hit& h : bassA) put(p, 0, kBass, h.step, {h.note}, h.gate, h.velocity);
  for (const Hit& h : bassB) put(p, 1, kBass, h.step, {h.note}, h.gate, h.velocity);

  p.chain[0] = {0, 2};
  p.chain[1] = {1, 2};
  p.chainLength = 2;
}

// Plays the project on the firmware's synth, set up the way the board sets it up from the
// tracks' sounds, and returns the audio.
class SynthSink : public midi::Sink {
 public:
  explicit SynthSink(synth::Synth& s) : synth_(s) {}
  void send(const midi::Event& e) override {
    if (e.isNoteOn()) {
      synth_.noteOnPoly(e.channel(), e.d1, e.d2);
    } else if (e.isNoteOff()) {
      synth_.noteOff(e.channel(), e.d1);
    }
  }

 private:
  synth::Synth& synth_;
};

std::vector<int16_t> renderBayMud(const std::vector<uint8_t>& file, float seconds) {
  // Loaded the way the board loads it, through SeqMode, which works out the synth's setup.
  auto project = std::make_unique<seq::Project>();
  auto fake = std::make_unique<FakeSeq>();
  auto sequencer = std::make_unique<seq::Sequencer>(*project, *fake);
  auto mode = std::make_unique<ui::SeqMode>(*project, *sequencer, *fake);
  mode->begin();
  fake->sdFiles["demo"] = file;
  if (!mode->loadSd("demo")) {
    std::fprintf(stderr, "the Bay Mud demo doesn't load\n");
    return {};
  }
  const auto setup = std::make_unique<ui::SynthSetup>(fake->synth);

  auto s = std::make_unique<synth::Synth>();
  s->prepare(synth::kDefaultSampleRate);
  auto fxPreset = std::make_unique<synth::Preset>(synth::factoryPreset(setup->fxPreset));
  fxPreset->fx = setup->fx;
  s->setPreset(*fxPreset);
  for (int ch = 0; ch < 16; ++ch) {
    const ui::SynthSetup::Part& part = setup->parts[ch];
    if (!part.used) continue;
    synth::Patch patch = part.patch;
    patch.gain *= static_cast<float>(part.level) / 100.0f;
    s->setPart(static_cast<uint8_t>(ch), patch, part.voices);
  }
  SynthSink sink(*s);
  auto player = std::make_unique<seq::Sequencer>(*project, sink);
  player->start();

  const uint32_t microsPerBlock =
      static_cast<uint32_t>(1000000.0f * synth::kBlockSize / synth::kDefaultSampleRate);
  std::vector<int16_t> out;
  int16_t block[synth::kBlockSize];
  const int blocks = static_cast<int>(seconds * synth::kDefaultSampleRate / synth::kBlockSize);
  for (int i = 0; i < blocks; ++i) {
    player->advanceMicros(microsPerBlock);
    s->renderBlock(block);
    out.insert(out.end(), block, block + synth::kBlockSize);
  }
  return out;
}

// ---- Sistra

std::vector<uint8_t> readFile(const std::string& path) {
  std::vector<uint8_t> out;
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return out;
  uint8_t buffer[4096];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.insert(out.end(), buffer, buffer + n);
  std::fclose(f);
  return out;
}

class MemorySource : public sistra::ByteSource {
 public:
  explicit MemorySource(const std::vector<uint8_t>& bytes) : bytes_(bytes) {}
  uint32_t size() const override { return static_cast<uint32_t>(bytes_.size()); }
  bool read(uint32_t offset, void* out, uint32_t length) override {
    if (offset + length > bytes_.size()) return false;
    std::memcpy(out, bytes_.data() + offset, length);
    return true;
  }

 private:
  const std::vector<uint8_t>& bytes_;
};

enum SistraTrack { kKick, kSnare, kHat, kOpenHat, kClaves, kBell, kKantele, kSaturn, kSistraTracks };
const char* const kSamplePaths[kSistraTracks] = {
    "demo/kick.wav",  "demo/snare.wav", "demo/hat closed.wav", "demo/hat open.wav",
    "demo/claves.wav", "demo/bell.wav", "demo/kantele.wav",    "demo/saturn.wav"};

// "demo": a swung beat at 96 BPM from a CR-78, a snare sting and cymbals, claves, a
// bell every two bars, kantele phrases pitched by step locks into the delay, and NASA's
// recording of Saturn's radio emissions looping under it all. Two patterns, A A A B.
void makeSistra(sistra::Project& p) {
  using namespace sistra;
  p.reset();
  std::snprintf(p.name, sizeof(p.name), "demo");
  p.bpmHundredths = 9600;
  p.swing = 57;
  p.mix.delaySync = 3;  // 3/16
  p.mix.delayFeedback = 55;
  p.mix.reverbSize = 100;
  for (int t = 0; t < kSistraTracks; ++t) {
    p.tracks[t].sound.sample = static_cast<uint8_t>(p.slotFor(kSamplePaths[t], 32000));
  }
  Sound& hat = p.tracks[kHat].sound;
  hat.choke = 1;
  hat.level = 90;
  p.tracks[kOpenHat].sound.choke = 1;
  p.tracks[kOpenHat].sound.level = 70;
  p.tracks[kSnare].sound.reverbSend = 35;
  p.tracks[kClaves].sound.level = 75;
  p.tracks[kClaves].sound.delaySend = 40;
  Sound& bell = p.tracks[kBell].sound;
  bell.level = 60;
  bell.reverbSend = 90;
  bell.pitch = 3;  // the bell sounds about G; up to A# sits on the kantele's D minor
  Sound& kantele = p.tracks[kKantele].sound;
  kantele.level = 85;
  kantele.delaySend = 70;
  kantele.reverbSend = 40;
  kantele.poly = 3;
  Sound& saturn = p.tracks[kSaturn].sound;
  saturn.loopMode = LoopMode::PingPong;
  saturn.loop = 20000;
  saturn.oneShot = false;
  saturn.attack = 100;
  saturn.release = 100;
  saturn.filter = FilterType::LowPass;
  saturn.cutoff = 85;
  saturn.level = 65;
  saturn.reverbSend = 70;

  auto hit = [&](int pattern, int track, int step, int velocity = 100) {
    Step* s = p.steps.findOrCreate(pattern, track, step);
    s->velocity = static_cast<uint8_t>(velocity);
    return s;
  };
  auto note = [&](int pattern, int step, int semitones, int velocity) {
    hit(pattern, kKantele, step, velocity);
    if (semitones) p.locks.set(pattern, kKantele, step, Param::Pitch, 64 + semitones);
  };

  for (int pattern = 0; pattern < 2; ++pattern) {
    // Hats on the eighths, accents on the beat, the open hat choking the closed.
    for (int st = 0; st < 16; st += 2) hit(pattern, kHat, st, st % 4 ? 55 : 95);
    hit(pattern, kOpenHat, 14, 80);
    p.steps.erase(pattern, kHat, 14);
    for (int st : {4, 12}) hit(pattern, kSnare, st, 105);
    hit(pattern, kClaves, 3, 70);
    hit(pattern, kClaves, 11, 60);
    // The texture: one long note, held over 32 steps.
    hit(pattern, kSaturn, 0, 100)->gate = 31 * kGateUnit;
    p.lengths[pattern][kSaturn] = 32;
    p.lengths[pattern][kBell] = 32;
  }
  // A: a straight kick, a ghost snare, and a rising kantele phrase.
  for (int st : {0, 6, 10}) hit(0, kKick, st, st ? 95 : 115);
  hit(0, kSnare, 15, 40)->probability = 60;
  hit(0, kHat, 13)->ratchet = 3;
  hit(0, kBell, 0, 90);
  note(0, 0, 0, 100);
  note(0, 3, 3, 80);
  note(0, 6, 7, 90);
  note(0, 10, 5, 75);
  note(0, 12, 3, 70);
  // B: a busier kick, a snare fill, and the phrase falling an octave.
  for (int st : {0, 3, 6, 10, 13}) hit(1, kKick, st, st % 2 ? 85 : 110);
  hit(1, kSnare, 14, 80)->ratchet = 2;
  hit(1, kSnare, 15, 95);
  note(1, 0, 10, 95);
  note(1, 2, 7, 80);
  note(1, 4, 5, 85);
  note(1, 8, 3, 80);
  note(1, 11, 0, 90);
  note(1, 14, -2, 70);
  p.locks.set(1, kKantele, 14, Param::Cutoff, 70);

  p.chain[0] = {0, 3};
  p.chain[1] = {1, 1};
  p.chainLength = 2;
}

// Every voice busy, for the board's System page: the demo's eight samples on 16 tracks.
// Tracks 1-8 hit their sample on every step, with ratchets; tracks 9-16 hold long looping
// notes, four at a time, pitched about by locks. Both sends are up everywhere, and with
// `filters` every track has a resonant filter, the heaviest a voice gets.
void makeStress(sistra::Project& p, bool filters, bool adpcm = false) {
  using namespace sistra;
  p.reset();
  std::snprintf(p.name, sizeof(p.name), "%s",
                adpcm ? "stress-adpcm" : filters ? "stress" : "stress-nofilter");
  p.bpmHundredths = 14000;
  p.mix.delayFeedback = 60;
  p.mix.reverbSize = 110;
  const FilterType kinds[] = {FilterType::LowPass, FilterType::HighPass, FilterType::BandPass};
  for (int t = 0; t < kTracks; ++t) {
    Sound& s = p.tracks[t].sound;
    s.sample = static_cast<uint8_t>(
        p.slotFor(kSamplePaths[t % kSistraTracks], adpcm ? 32000 | kAdpcmBit : 32000));
    s.level = 70;
    s.delaySend = 50;
    s.reverbSend = 60;
    if (filters) {
      s.filter = kinds[t % 3];
      s.cutoff = static_cast<uint8_t>(60 + 4 * t);
      s.resonance = 60;
    }
    if (t >= kSistraTracks) {
      s.loopMode = t % 2 ? LoopMode::PingPong : LoopMode::Forward;
      s.loop = 16000;
      s.oneShot = false;
      s.attack = 40;
      s.release = 60;
      s.poly = 4;
      s.reverse = t % 4 == 3;
    }
  }
  for (int t = 0; t < kTracks; ++t) {
    for (int st = 0; st < 16; ++st) {
      if (t < kSistraTracks) {
        Step* s = p.steps.findOrCreate(0, t, st);
        s->velocity = 100;
        if (st % 4 == 3) s->ratchet = 2;
      } else if (st % 2 == (t % 2)) {
        // A note every other step, each held for eight: four going at once per track.
        Step* s = p.steps.findOrCreate(0, t, st);
        s->velocity = 100;
        s->gate = 8 * kGateUnit;
        p.locks.set(0, t, st, Param::Pitch, 64 + ((st * 5 + t) % 25) - 12);
      }
    }
  }
}

bool noneInUse(const sistra::PoolEntry&, void*) { return false; }

// Plays the project the way Sistra does: each sample imported into a pool at its rate, by
// the board's own importer, then the player and engine.
// `mostVoices` and `meanVoices`, when given, get the most voices going at once and the
// average over every block. With `adpcmBeam` 0 or more, each sample goes through IMA
// ADPCM and back first, coded with that look-ahead (0 for none), so the voices play what
// an ADPCM pool would give them.
std::vector<int16_t> renderSistra(const sistra::Project& saved, const std::string& samples,
                                  float seconds, int* mostVoices = nullptr,
                                  float* meanVoices = nullptr, int adpcmBeam = -1) {
  using namespace sistra;
  RamPoolStorage flash(8 * 1024 * 1024);
  Pool pool(flash);
  pool.mount();
  auto project = std::make_unique<Project>(saved);
  auto engine = std::make_unique<Engine>();
  engine->prepare();
  auto player = std::make_unique<Player>(*project, *engine);
  auto importer = std::make_unique<Importer>();
  std::vector<std::vector<int16_t>> decoded;
  decoded.reserve(kProjectSamples);
  for (int slot = 0; slot < kProjectSamples; ++slot) {
    const SampleSlot& s = project->samples[slot];
    if (!s.used()) continue;
    const std::string path = samples + "/" + (std::strchr(s.path, '/') + 1);
    const std::vector<uint8_t> bytes = readFile(path);
    MemorySource source(bytes);
    PoolEntry entry;
    entry.pathHash = hashText(s.path);
    entry.fileSize = static_cast<uint32_t>(bytes.size());
    entry.fileTime = 1;
    std::snprintf(entry.name, sizeof(entry.name), "%s", s.path);
    int index = -1;
    const ImportResult r = importer->run(source, pool, entry, s.rate, noneInUse, nullptr, nullptr,
                                         nullptr, &index);
    if (r != ImportResult::Ok) {
      std::fprintf(stderr, "%s: %s\n", path.c_str(), importResultText(r));
      return {};
    }
    SampleRef ref = sampleRef(pool, index);
    if (adpcmBeam >= 0) {
      decoded.push_back(ima_adpcm::roundTrip(ref.data, ref.frames, adpcmBeam));
      double signal = 0.0, noise = 0.0;
      for (uint32_t i = 0; i < ref.frames; ++i) {
        const double e = static_cast<double>(decoded.back()[i]) - ref.data[i];
        signal += static_cast<double>(ref.data[i]) * ref.data[i];
        noise += e * e;
      }
      std::printf("  %-22s %6u frames  SNR %5.1f dB\n", s.path, static_cast<unsigned>(ref.frames),
                  10.0 * std::log10(signal / (noise > 0.0 ? noise : 1e-9)));
      ref.data = decoded.back().data();
    }
    player->setSample(slot, ref);
  }
  PlayerCommand play;
  play.type = PlayerCommand::Play;
  player->command(play);
  const int frames = static_cast<int>(seconds * kSampleRate);
  std::vector<int16_t> out;
  int most = 0;
  long total = 0;
  int blocks = 0;
  for (int f = 0; f < frames; f += kBlockFrames) {
    player->process();
    int16_t block[kBlockFrames];
    engine->render(block);
    out.insert(out.end(), block, block + kBlockFrames);
    const int going = engine->activeVoices();
    most = going > most ? going : most;
    total += going;
    ++blocks;
  }
  if (mostVoices) *mostVoices = most;
  if (meanVoices) *meanVoices = blocks ? static_cast<float>(total) / static_cast<float>(blocks) : 0.0f;
  return out;
}

}  // namespace

double snr(const std::vector<int16_t>& clean, const std::vector<int16_t>& coded) {
  double signal = 0.0, noise = 0.0;
  for (size_t i = 0; i < clean.size(); ++i) {
    const double d = static_cast<double>(coded[i]) - clean[i];
    signal += static_cast<double>(clean[i]) * clean[i];
    noise += d * d;
  }
  return 10.0 * std::log10(signal / (noise > 0.0 ? noise : 1e-9));
}

// The Sistra demo played from 16-bit samples and from ADPCM ones, coded with no look-ahead
// and with more and more of it. It writes demo-sistra-16bit.wav, demo-sistra-adpcm.wav
// (no look-ahead) and demo-sistra-adpcm-lookahead.wav (the most), and what each changed,
// 24dB up to hear what it is.
bool compareAdpcm(const std::string& demos, const std::string& renders) {
  auto project = std::make_unique<sistra::Project>();
  makeSistra(*project);
  const std::string samples = demos + "/samples/demo";
  const std::vector<int16_t> clean = renderSistra(*project, samples, 24.0f);
  if (clean.empty()) return false;
  const uint32_t rate = sistra::kSampleRate;
  bool ok = writeWav(renders + "/demo-sistra-16bit.wav", clean, rate);
  const int beams[] = {0, 4, 16, 64};
  for (int beam : beams) {
    std::printf("IMA ADPCM, %d-frame blocks, look-ahead %d\n", ima_adpcm::kBlockFrames, beam);
    const std::clock_t began = std::clock();
    const std::vector<int16_t> coded = renderSistra(*project, samples, 24.0f, nullptr, nullptr, beam);
    const double took = static_cast<double>(std::clock() - began) / CLOCKS_PER_SEC;
    if (coded.size() != clean.size()) return false;
    std::printf("  the mix: SNR %.1f dB (%.1fs to code and play)\n", snr(clean, coded), took);
    if (beam != 0 && beam != beams[3]) continue;
    std::vector<int16_t> loud(clean.size());
    for (size_t i = 0; i < clean.size(); ++i) {
      const int up = (coded[i] - clean[i]) * 16;
      loud[i] = static_cast<int16_t>(up > 32767 ? 32767 : up < -32768 ? -32768 : up);
    }
    const std::string name = beam == 0 ? "demo-sistra-adpcm" : "demo-sistra-adpcm-lookahead";
    ok &= writeWav(renders + "/" + name + ".wav", coded, rate) &&
          writeWav(renders + "/" + name + "-diff-24db.wav", loud, rate);
  }
  return ok;
}

int main(int argc, char** argv) {
  if (argc == 4 && std::strcmp(argv[3], "adpcm") == 0) {
    return compareAdpcm(argv[1], argv[2]) ? 0 : 1;
  }
  if (argc != 3) {
    std::fprintf(stderr, "make_demos <demos folder> <renders folder> [adpcm]\n");
    return 2;
  }
  const std::string demos = argv[1];
  const std::string renders = argv[2];
  bool ok = true;

  auto project = std::make_unique<seq::Project>();
  makeBayMud(*project);
  std::vector<uint8_t> bytes(static_cast<size_t>(seq::encodeProject(*project, nullptr, 0)));
  seq::encodeProject(*project, bytes.data(), static_cast<int>(bytes.size()));
  ok &= writeFile(demos + "/baymud/projects/Bay Mud demo.mud", bytes.data(), bytes.size());
  std::printf("wrote Bay Mud demo.mud: %zu bytes, %d steps\n", bytes.size(), project->steps.size());
  const std::vector<int16_t> audio = renderBayMud(bytes, 24.0f);
  ok &= !audio.empty() && writeWav(renders + "/demo-baymud.wav", audio,
                                   static_cast<uint32_t>(synth::kDefaultSampleRate));

  auto sistraProject = std::make_unique<sistra::Project>();
  makeSistra(*sistraProject);
  std::vector<uint8_t> sis(static_cast<size_t>(sistra::encodeProject(*sistraProject, nullptr, 0)));
  sistra::encodeProject(*sistraProject, sis.data(), static_cast<int>(sis.size()));
  auto check = std::make_unique<sistra::Project>();
  ok &= sistra::decodeProject(sis.data(), static_cast<int>(sis.size()), check.get());
  ok &= writeFile(demos + "/sistra/projects/demo.sis", sis.data(), sis.size());
  std::printf("wrote demo.sis: %zu bytes\n", sis.size());
  const std::vector<int16_t> sound = renderSistra(*check, demos + "/samples/demo", 24.0f);
  ok &= !sound.empty() && writeWav(renders + "/demo-sistra.wav", sound, sistra::kSampleRate);

  for (int kind = 0; kind < 3; ++kind) {
    auto stress = std::make_unique<sistra::Project>();
    makeStress(*stress, kind != 1, kind == 2);
    std::vector<uint8_t> data(static_cast<size_t>(sistra::encodeProject(*stress, nullptr, 0)));
    sistra::encodeProject(*stress, data.data(), static_cast<int>(data.size()));
    auto back = std::make_unique<sistra::Project>();
    ok &= sistra::decodeProject(data.data(), static_cast<int>(data.size()), back.get());
    const std::string name = std::string(stress->name) + ".sis";
    ok &= writeFile(renders + "/" + name, data.data(), data.size());
    int most = 0;
    float mean = 0.0f;
    ok &= !renderSistra(*back, demos + "/samples/demo", 8.0f, &most, &mean).empty();
    std::printf("wrote %s: %zu bytes, %d voices at most, %.1f on average\n", name.c_str(),
                data.size(), most, static_cast<double>(mean));
  }
  return ok ? 0 : 1;
}
