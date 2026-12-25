#include "clack_bench.h"

#ifdef CLACK_BENCH

#include <cstdint>
#include <cstdio>

#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace clack_fw {
namespace {

using clack::LoopParam;
using clack::SongParam;

constexpr const char* kTag = "bench";
constexpr uint32_t kCyclesPerBlock = 240000000 / clack::kSampleRate * clack::kBlockFrames;
constexpr int kBlocks = 1000;  // 2s of sound per load

enum Fx : uint32_t {
  kPlain = 0,
  kDrive = 1,
  kGrit = 2,
  kFilter = 4,
  kRing = 8,
  kSends = 16,
  kMaster = 32,
  kPunch = 64,
  kAll = 127,
};

struct Load {
  const char* name;
  int voices;
  uint32_t fx;
};

constexpr Load kLoads[] = {
    {"nothing", 0, kPlain},
    {"24 voices", 24, kPlain},
    {"24 voices, drive", 24, kDrive},
    {"24 voices, grit", 24, kGrit},
    {"24 voices, filters", 24, kFilter},
    {"24 voices, resonators", 24, kRing},
    {"24 voices, echo, reverb", 24, kSends},
    {"24 voices, master effects", 24, kMaster},
    {"24 voices, punch-in", 24, kPunch},
    {"24 voices, everything", 24, kAll},
};

struct Meter {
  uint64_t total = 0;
  uint32_t peak = 0;
  int blocks = 0;
  int over = 0;  // blocks over 80%
  void add(uint32_t cycles) {
    total += cycles;
    if (cycles > peak) peak = cycles;
    if (cycles > kCyclesPerBlock * 8 / 10) ++over;
    ++blocks;
  }
  void log(const char* name, int voices) const {
    ESP_LOGI(kTag, "%-28s %2d voices  average %3lu%%  peak %3lu%%  %d over 80%%", name, voices,
             static_cast<unsigned long>(total / static_cast<uint64_t>(blocks) * 100 / kCyclesPerBlock),
             static_cast<unsigned long>(static_cast<uint64_t>(peak) * 100 / kCyclesPerBlock), over);
  }
};

void setUp(clack::Params& params, uint32_t fx) {
  params.reset();
  for (int l = 0; l < clack::kLoops; ++l) {
    if (fx & kDrive) params.set(l, LoopParam::Drive, 60);
    if (fx & kGrit) params.set(l, LoopParam::Grit, 50);
    if (fx & kFilter) {
      params.set(l, LoopParam::Filter, 1 + l % 3);
      params.set(l, LoopParam::Cutoff, 60);
      params.set(l, LoopParam::Resonance, 60);
    }
    if (fx & kRing) params.set(l, LoopParam::Ring, 60);
    if (fx & kSends) {
      params.set(l, LoopParam::Echo, 50);
      params.set(l, LoopParam::Reverb, 50);
    }
  }
  if (fx & kMaster) {
    params.set(SongParam::Drive, 50);
    params.set(SongParam::Grit, 40);
    params.set(SongParam::Sweep, 30);
  }
}

// Keeps `voices` sounding, each from a different part of the flash.
void run(const clack::SampleBank& bank, clack::Engine& engine, clack::Params& params,
         const Load& load) {
  setUp(params, load.fx);
  engine.prepare();
  for (int l = 0; l < clack::kLoops; ++l) engine.setLoop(l, params);
  engine.setMaster(params, 16000.0f, 0.0f);
  engine.setPunch(load.fx & kPunch ? clack::Punch::Reverse : clack::Punch::None);
  float out[clack::kBlockFrames];
  int next = 0;
  Meter meter;
  for (int b = 0; b < kBlocks; ++b) {
    while (engine.activeVoices() < load.voices) {
      const int sound = next % bank.count();
      const float speed = 0.5f + static_cast<float>(next % 7) * 0.2f;
      engine.play(next % clack::kLoops, bank.press(sound, next % bank.takes(sound)), speed, 0.4f, 0);
      ++next;
    }
    const uint32_t start = esp_cpu_get_cycle_count();
    engine.render(out);
    meter.add(esp_cpu_get_cycle_count() - start);
  }
  meter.log(load.name, engine.activeVoices());
}

// The looper by itself, with all eight loops going round and as many hits as it holds.
void runLooper(clack::Engine& engine, clack::Looper& looper, clack::Params& params) {
  params.reset();
  engine.prepare();
  looper.newSong();
  params.set(SongParam::TempoFrom, static_cast<int>(clack::TempoFrom::Set));
  const auto send = [&](clack::Command::Type type, int index, int value) {
    clack::Command c;
    c.type = type;
    c.index = static_cast<uint8_t>(index);
    c.value = static_cast<uint8_t>(value);
    looper.command(c, 0);
  };
  for (int l = 0; l < clack::kLoops; ++l) {
    send(clack::Command::Tap, l, 0);
    for (int h = 0; h < clack::Looper::kMaxHits / clack::kLoops; ++h) {
      send(clack::Command::PadOn, h % clack::kPads, clack::kPlainVelocity);
      looper.process();
      send(clack::Command::PadOff, h % clack::kPads, 0);
      looper.process();
      // The queue of notes to send is nobody else's yet.
      midi::Event e;
      while (looper.takeMidi(e)) {
      }
    }
    send(clack::Command::Tap, l, 0);
    // Recording that much takes long enough for the idle task to be missed.
    vTaskDelay(1);
  }
  Meter alone;
  Meter both;
  float out[clack::kBlockFrames];
  for (int b = 0; b < kBlocks; ++b) {
    const uint32_t start = esp_cpu_get_cycle_count();
    looper.process();
    const uint32_t middle = esp_cpu_get_cycle_count();
    engine.render(out);
    const uint32_t end = esp_cpu_get_cycle_count();
    alone.add(middle - start);
    both.add(end - start);
  }
  char name[40];
  std::snprintf(name, sizeof(name), "looper, %d hits", looper.hitCount());
  alone.log(name, engine.activeVoices());
  both.log("looper and engine", engine.activeVoices());
}

// The most a song is likely to ask for: eight loops with a hit on every 16th, all landing in
// the same block, their releases too, and every effect on.
void runSong(clack::Engine& engine, clack::Looper& looper, clack::Params& params) {
  setUp(params, kAll);
  engine.prepare();
  looper.newSong();
  params.set(SongParam::TempoFrom, static_cast<int>(clack::TempoFrom::Set));
  params.set(SongParam::Tempo, 14000);
  params.set(SongParam::Quantize, 1);
  params.set(SongParam::Bars, 1);
  const auto send = [&](clack::Command::Type type, int index, int value) {
    clack::Command c;
    c.type = type;
    c.index = static_cast<uint8_t>(index);
    c.value = static_cast<uint8_t>(value);
    looper.command(c, 0);
  };
  const auto pass = [&](int blocks) {
    midi::Event e;
    for (int b = 0; b < blocks; ++b) {
      looper.process();
      while (looper.takeMidi(e)) {
      }
    }
  };
  constexpr int kStepBlocks = 53;  // a 16th at 140 BPM
  for (int l = 0; l < clack::kLoops; ++l) {
    send(clack::Command::Tap, l, 0);
    for (int h = 0; h < 16; ++h) {
      send(clack::Command::PadOn, (l * 3 + h) % clack::kPads, clack::kPlainVelocity);
      pass(kStepBlocks / 2);
      send(clack::Command::PadOff, (l * 3 + h) % clack::kPads, 0);
      pass(kStepBlocks - kStepBlocks / 2);
    }
    pass(kStepBlocks);
    vTaskDelay(1);
  }
  Meter alone;
  Meter both;
  float out[clack::kBlockFrames];
  for (int b = 0; b < kBlocks; ++b) {
    const uint32_t start = esp_cpu_get_cycle_count();
    looper.process();
    const uint32_t middle = esp_cpu_get_cycle_count();
    engine.render(out);
    const uint32_t end = esp_cpu_get_cycle_count();
    alone.add(middle - start);
    both.add(end - start);
  }
  char name[40];
  std::snprintf(name, sizeof(name), "busy song's looper, %d hits", looper.hitCount());
  alone.log(name, engine.activeVoices());
  both.log("busy song, everything", engine.activeVoices());
}

}  // namespace

void benchEngine(const clack::SampleBank& bank, clack::Engine& engine, clack::Looper& looper,
                 clack::Params& params) {
  // The serial port only comes up some seconds after a reset, so a monitor has time to
  // open it before anything is logged.
  vTaskDelay(pdMS_TO_TICKS(15000));
  ESP_LOGI(kTag, "%d sounds; free heap %u, internal %u", bank.count(),
           static_cast<unsigned>(esp_get_free_heap_size()),
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
  for (int round = 1; round <= 2; ++round) {
    ESP_LOGI(kTag, "round %d", round);
    for (const Load& load : kLoads) {
      run(bank, engine, params, load);
      // So the idle task runs, the watchdog stays quiet, and the line goes out.
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    runLooper(engine, looper, params);
    vTaskDelay(pdMS_TO_TICKS(20));
    runSong(engine, looper, params);
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  ESP_LOGI(kTag, "done");
  params.reset();
  looper.newSong();
  engine.prepare();
}

}  // namespace clack_fw

#endif  // CLACK_BENCH
