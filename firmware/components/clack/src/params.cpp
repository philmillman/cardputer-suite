#include "clack/params.h"

#include <cstdio>

#include "clack/kits.h"

namespace clack {
namespace {

constexpr const char* kOffOn[] = {"off", "on"};
constexpr const char* kFilters[] = {"off", "low-pass", "high-pass", "band-pass"};
constexpr const char* kDirections[] = {"forward", "backward", "ping-pong"};
constexpr const char* kSpeeds[] = {"half", "normal", "double"};
constexpr const char* kLengths[] = {"locked", "free"};
constexpr const char* kTempoFrom[] = {"first loop", "set by hand", "midi clock"};
constexpr const char* kBars[] = {"when closed", "1", "2", "4", "8", "16"};
constexpr const char* kGrids[] = {"1/4", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32"};
constexpr const char* kFeels[] = {"straight", "triplets"};
constexpr const char* kScales[] = {"minor penta", "major penta", "minor", "major", "chromatic"};
constexpr const char* kEchoTimes[] = {"1/32", "1/16", "1/8 triplet", "1/8", "1/8 dotted", "1/4"};
constexpr const char* kPunchSizes[] = {"1/32", "1/16", "1/8", "1/4"};
constexpr const char* kTilts[] = {"off", "sweep", "drive", "grit", "echo", "reverb"};
constexpr const char* kShakes[] = {"off", "stutter", "roll the dice"};
constexpr const char* kKitNames[] = {"best of", "thock", "tick", "latch", "tonal", "dice"};
static_assert(sizeof(kKitNames) / sizeof(kKitNames[0]) == kKits, "a name for each kit");

constexpr ParamInfo kLoopInfo[] = {
    {"volume", 0, 100, 75, 5, 20},
    {"kit", 0, kKits - 1, 0, 1, 1, kKitNames},
    {"releases", 0, 1, 1, 1, 1, kOffOn},
    {"pitch", -24, 24, 0, 1, 12},
    {"drive", 0, 100, 0, 5, 20},
    {"grit", 0, 100, 0, 5, 20},
    {"filter", 0, 3, 0, 1, 1, kFilters},
    {"cutoff", 0, 100, 60, 5, 20},
    {"resonance", 0, 100, 20, 5, 20},
    {"resonator", 0, 100, 0, 5, 20},
    {"tuned to", 36, 84, 48, 1, 12},
    {"ringing", 0, 100, 60, 5, 20},
    {"echo", 0, 100, 0, 5, 20},
    {"reverb", 0, 100, 0, 5, 20},
    {"chance", 0, 100, 100, 5, 20},
    {"direction", 0, 2, 0, 1, 1, kDirections},
    {"speed", 0, 2, 1, 1, 1, kSpeeds},
    {"length", 0, 1, 0, 1, 1, kLengths},
    {"mute", 0, 1, 0, 1, 1, kOffOn},
    {"solo", 0, 1, 0, 1, 1, kOffOn},
};
static_assert(sizeof(kLoopInfo) / sizeof(kLoopInfo[0]) == kLoopParams, "every loop setting");

constexpr ParamInfo kSongInfo[] = {
    {"tempo", 4000, 30000, 12000, 100, 1000},  // hundredths of a BPM
    {"tempo from", 0, 2, 0, 1, 1, kTempoFrom},
    {"beats in a bar", 2, 7, 4, 1, 1},
    {"bars to record", 0, 5, 0, 1, 1, kBars},
    {"metronome", 0, 1, 0, 1, 1, kOffOn},
    {"quantize", 0, 1, 0, 1, 1, kOffOn},
    {"grid", 0, 5, 3, 1, 1, kGrids},
    {"humanize", 0, 100, 15, 5, 20},
    {"rolls", 0, 1, 0, 1, 1, kFeels},
    {"scale", 0, 4, 0, 1, 1, kScales},
    {"pitched pads", 0, 1, 0, 1, 1, kOffOn},
    {"volume", 0, 100, 75, 5, 20},
    {"echo time", 0, 5, 4, 1, 1, kEchoTimes},
    {"echo repeats", 0, 100, 45, 5, 20},
    {"echo tone", 0, 100, 50, 5, 20},
    {"echo level", 0, 100, 70, 5, 20},
    {"reverb size", 0, 100, 60, 5, 20},
    {"reverb decay", 0, 100, 60, 5, 20},
    {"reverb level", 0, 100, 70, 5, 20},
    {"drive", 0, 100, 0, 5, 20},
    {"grit", 0, 100, 0, 5, 20},
    {"sweep", -100, 100, 0, 5, 20},
    {"punch-in size", 0, 3, 2, 1, 1, kPunchSizes},
    {"tilt moves", 0, 5, 0, 1, 1, kTilts},
    {"tilt depth", -100, 100, 100, 5, 20},
    {"shake plays", 0, 2, 0, 1, 1, kShakes},
    {"send clock", 0, 1, 0, 1, 1, kOffOn},
    {"notes in", 0, 1, 1, 1, 1, kOffOn},
    {"notes in channel", 0, 16, 0, 1, 4},  // 0 is any
    {"notes out", 0, 1, 0, 1, 1, kOffOn},
};
static_assert(sizeof(kSongInfo) / sizeof(kSongInfo[0]) == kSongParams, "every song setting");

int clamp(int v, const ParamInfo& i) { return v < i.min ? i.min : (v > i.max ? i.max : v); }

}  // namespace

const ParamInfo& info(LoopParam p) { return kLoopInfo[static_cast<int>(p)]; }
const ParamInfo& info(SongParam p) { return kSongInfo[static_cast<int>(p)]; }

int gridTicks(int grid) {
  static constexpr int kTicks[] = {960, 480, 320, 240, 160, 120};
  return kTicks[grid < 0 || grid > 5 ? 3 : grid];
}

void format(LoopParam p, int value, char* out, int size) {
  const ParamInfo& i = info(p);
  const size_t n = static_cast<size_t>(size);
  value = clamp(value, i);
  if (i.names) {
    std::snprintf(out, n, "%s", i.names[value - i.min]);
  } else if (p == LoopParam::Pitch) {
    std::snprintf(out, n, value ? "%+d st" : "0 st", value);
  } else if (p == LoopParam::RingNote) {
    static constexpr const char* kNotes[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    std::snprintf(out, n, "%s%d", kNotes[value % 12], value / 12 - 1);
  } else {
    std::snprintf(out, n, "%d%%", value);
  }
}

void format(SongParam p, int value, char* out, int size) {
  const ParamInfo& i = info(p);
  const size_t n = static_cast<size_t>(size);
  value = clamp(value, i);
  if (i.names) {
    std::snprintf(out, n, "%s", i.names[value - i.min]);
  } else if (p == SongParam::Tempo) {
    std::snprintf(out, n, "%d.%d", value / 100, value / 10 % 10);
  } else if (p == SongParam::BeatsPerBar) {
    std::snprintf(out, n, "%d", value);
  } else if (p == SongParam::NotesInChannel) {
    if (value) {
      std::snprintf(out, n, "%d", value);
    } else {
      std::snprintf(out, n, "any");
    }
  } else if (p == SongParam::Sweep) {
    if (value == 0) {
      std::snprintf(out, n, "off");
    } else {
      std::snprintf(out, n, "%s %d%%", value < 0 ? "low" : "high", value < 0 ? -value : value);
    }
  } else {
    std::snprintf(out, n, "%d%%", value);
  }
}

void Params::reset() {
  for (int l = 0; l < kLoops; ++l) resetLoop(l);
  for (int p = 0; p < kSongParams; ++p) song_[p].store(kSongInfo[p].normal, std::memory_order_relaxed);
  version_.fetch_add(1, std::memory_order_release);
}

void Params::resetLoop(int loop) {
  for (int p = 0; p < kLoopParams; ++p) {
    loop_[loop][p].store(kLoopInfo[p].normal, std::memory_order_relaxed);
  }
  version_.fetch_add(1, std::memory_order_release);
}

void Params::set(int loop, LoopParam p, int value) {
  if (loop < 0 || loop >= kLoops) return;
  const int16_t v = static_cast<int16_t>(clamp(value, info(p)));
  if (loop_[loop][static_cast<int>(p)].exchange(v, std::memory_order_relaxed) != v) {
    version_.fetch_add(1, std::memory_order_release);
  }
}

void Params::set(SongParam p, int value) {
  const int16_t v = static_cast<int16_t>(clamp(value, info(p)));
  if (song_[static_cast<int>(p)].exchange(v, std::memory_order_relaxed) != v) {
    version_.fetch_add(1, std::memory_order_release);
  }
}

bool Params::audible(int loop) const {
  if (get(loop, LoopParam::Mute)) return false;
  if (get(loop, LoopParam::Solo)) return true;
  for (int l = 0; l < kLoops; ++l) {
    if (get(l, LoopParam::Solo)) return false;
  }
  return true;
}

}  // namespace clack
