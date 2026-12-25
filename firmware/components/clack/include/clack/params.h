#pragma once
#include <atomic>
#include <cstdint>

#include "clack/audio.h"

namespace clack {

// Every setting is a small whole number in one table, so the pages, the song file and the
// audio task all agree on its range. The UI writes them and the audio task reads them, with
// no lock: each is one atomic, and `version` says when to look again.

// Settings each loop has. Song files keep them by place, so add to the end.
enum class LoopParam : uint8_t {
  Level, Kit, Releases, Pitch, Drive, Grit, Filter, Cutoff, Resonance, Ring, RingNote,
  RingDecay, Echo, Reverb, Chance, Direction, Speed, Length, Mute, Solo,
  kCount,
};

// Settings the whole song has. Added to at the end, too.
enum class SongParam : uint8_t {
  Tempo, TempoFrom, BeatsPerBar, Bars, Metronome, Quantize, Grid, Humanize, RollFeel, Scale,
  Pitched, Level, EchoTime, EchoRepeats, EchoTone, EchoLevel, ReverbSize, ReverbDecay,
  ReverbLevel, Drive, Grit, Sweep, PunchSize, TiltTo, TiltDepth, ShakeTo, ClockOut, NotesIn,
  NotesInChannel, NotesOut,
  kCount,
};

enum class FilterKind : uint8_t { Off, Low, High, Band };
enum class Direction : uint8_t { Forward, Backward, PingPong };
enum class Speed : uint8_t { Half, Normal, Double };
// Locked snaps a loop's length to the others'; free keeps it exactly as it was played.
enum class LengthMode : uint8_t { Locked, Free };
enum class TempoFrom : uint8_t { FirstLoop, Set, Midi };
enum class RollFeel : uint8_t { Straight, Triplet };
enum class Scale : uint8_t { MinorPentatonic, MajorPentatonic, Minor, Major, Chromatic };
enum class TiltTo : uint8_t { Off, Sweep, Drive, Grit, Echo, Reverb };
enum class ShakeTo : uint8_t { Off, Stutter, Dice };

constexpr int kLoopParams = static_cast<int>(LoopParam::kCount);
constexpr int kSongParams = static_cast<int>(SongParam::kCount);

struct ParamInfo {
  const char* label;
  int16_t min;
  int16_t max;
  int16_t normal;  // what a new song has
  int16_t step;    // what - and = move it by
  int16_t big;     // and with Shift held
  const char* const* names = nullptr;  // a name for each value, from min up
};

const ParamInfo& info(LoopParam p);
const ParamInfo& info(SongParam p);
// A setting as the pages show it.
void format(LoopParam p, int value, char* out, int size);
void format(SongParam p, int value, char* out, int size);

constexpr int kTicksPerBeat = 960;
// The quantize grid's step in ticks.
int gridTicks(int grid);

class Params {
 public:
  Params() { reset(); }
  // Back to a new song's.
  void reset();
  void resetLoop(int loop);

  int get(int loop, LoopParam p) const {
    return loop_[loop][static_cast<int>(p)].load(std::memory_order_relaxed);
  }
  int get(SongParam p) const { return song_[static_cast<int>(p)].load(std::memory_order_relaxed); }
  // Kept within the setting's range.
  void set(int loop, LoopParam p, int value);
  void set(SongParam p, int value);
  // Whether a loop is heard: not muted, and soloed if any is.
  bool audible(int loop) const;

  uint32_t version() const { return version_.load(std::memory_order_acquire); }

 private:
  std::atomic<int16_t> loop_[kLoops][kLoopParams];
  std::atomic<int16_t> song_[kSongParams];
  std::atomic<uint32_t> version_{1};
};

}  // namespace clack
