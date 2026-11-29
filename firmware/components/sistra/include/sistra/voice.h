#pragma once
#include <cstdint>

#include "sistra/audio.h"
#include "sistra/mod.h"

namespace sistra {

enum class LoopMode : uint8_t { Off, Forward, PingPong, kCount };
enum class FilterType : uint8_t { Off, LowPass, HighPass, BandPass, kCount };

// Sample data in the pool: mono at one of the pool's rates, either 16-bit frames at `data`
// or IMA ADPCM blocks at `blocks` (sistra/adpcm.h).
struct SampleRef {
  const int16_t* data = nullptr;
  const uint8_t* blocks = nullptr;
  uint32_t frames = 0;
  uint16_t rate = kSampleRate;  // in Hz
  bool loaded() const { return data || blocks; }
};

// Frames `from` to `from + count` of a sample, whichever way it's kept, for the screens and
// Crop. The range must be inside the sample.
void readFrames(const SampleRef& sample, uint32_t from, uint32_t count, int16_t* out);

// Frames of a sample one at a time, mostly in order, as the waveform reads them: an ADPCM
// block is decoded once for all the frames read from it in a row.
class FrameReader {
 public:
  explicit FrameReader(const SampleRef& sample) : sample_(sample) {}
  int16_t at(uint32_t frame);

 private:
  SampleRef sample_;
  uint32_t from_ = 0x80000000u;  // the first frame decoded into block_, or none
  int16_t block_[256];
};

// Everything one note needs, worked out by the caller from the track's sound, the step's
// locks and the velocity.
struct VoiceParams {
  SampleRef sample;
  float start = 0.0f;  // 0..1 of the sample
  float end = 1.0f;
  float loop = 0.0f;   // where the loop starts, 0..1 of the way from start to end
  LoopMode loopMode = LoopMode::Off;
  bool reverse = false;
  float pitch = 1.0f;  // playback speed, 2 is an octave up
  // One-shot plays to the end whatever the gate; otherwise the note releases with it.
  bool oneShot = true;
  float attackMs = 0.0f;
  float decayMs = 0.0f;   // 0 holds at full level
  float sustain = 1.0f;   // level the decay falls to
  float releaseMs = 30.0f;
  FilterType filter = FilterType::Off;
  float cutoffHz = 16000.0f;
  float resonance = 0.0f;  // 0..1
  float gain = 1.0f;       // velocity and level together
  float delaySend = 0.0f;  // 0..1
  float reverbSend = 0.0f;
  VoiceMod mod;
};

// Plays one sample. Starting, releasing and fading can be given a frame offset into the
// next block, so a note lands on the exact frame the sequencer meant.
class Voice {
 public:
  // About 2ms: long enough not to click, short enough to keep a hi-hat tight.
  static constexpr int kFadeFrames = 64;

  void start(const VoiceParams& params, int track, uint8_t note, uint32_t order, int offset);
  void release(int offset);
  // Ends the voice quickly without a click, for a choke, a retrigger or stealing.
  void fade(int offset);
  void kill() { state_ = State::Idle; }

  bool active() const { return state_ != State::Idle; }
  bool fading() const { return fading_ || fadeDelay_ >= 0; }
  bool releasing() const { return state_ == State::Release || fading_; }
  int track() const { return track_; }
  uint8_t note() const { return note_; }
  uint32_t order() const { return order_; }
  // Where playback is, 0..1 of the sample, for the screens.
  float position() const;
  // Changes the cutoff of a sounding note, for live tweaks.
  void setCutoff(float hz, float resonance);

  // True when the note's modulation moves it as it plays (VoiceMod::active).
  bool modulated() const { return p_.mod.active(); }
  // The modulation's next block, before render(): `trackLfo` is the track's shared LFO's
  // value, and the tilts are the board's, -1..1.
  void modulate(float trackLfo, float tiltX, float tiltY);

  // Adds one block into the three buses. `gain0` to `gain1` is the track's mixer level
  // across the block.
  void render(float* dry, float* delay, float* reverb, float gain0, float gain1);

 private:
  enum class State : uint8_t { Idle, Waiting, Attack, Decay, Sustain, Release };
  // What render() changes frame by frame, copied out of the voice for the block so it
  // stays in registers: the buses it writes to could otherwise be the voice's own floats.
  struct Hot;
  // An ADPCM voice's window of decoded frames, for the block.
  struct Window;
  // Frames `from` to `to` of a block, with no start, release or fade waiting inside them.
  // False when the note ended.
  template <FilterType F, bool Adpcm>
  static bool renderRun(Hot& h, Window& w, int from, int to, float* dry, float* delay,
                        float* reverb, float gain0, float gainStep);
  // The block from frame n, once the start delay is done.
  template <bool Adpcm>
  void renderBlock(int n, float* dry, float* delay, float* reverb, float gain0, float gain1);
  void renderAdpcm(int n, float* dry, float* delay, float* reverb, float gain0, float gain1);
  // Moves the window to the ADPCM block holding sample frame `frame`.
  static void startWindow(Window& w, uint32_t frame);
  // Decodes the window as far as frame `upTo` of it (0..256).
  static void decodeWindow(Window& w, uint32_t upTo);
  // Readies the window for the frames from `pos`, decoding what up to `want` of them will
  // read, and returns how many (1..want) can be played reading only the window.
  static int prepareWindow(Window& w, uint64_t pos, uint64_t step, bool backwards, int want);
  void updateFilter() { updateFilterAt(p_.cutoffHz); }
  void updateFilterAt(float hz);

  VoiceParams p_;
  State state_ = State::Idle;
  int track_ = -1;
  uint8_t note_ = 0;
  uint32_t order_ = 0;
  int startDelay_ = 0;
  int releaseDelay_ = -1;
  int fadeDelay_ = -1;
  bool fading_ = false;
  int fadeLeft_ = 0;

  // Playback in the sample, 32.32 frames from the region's start, counted forwards in
  // the direction of play.
  uint32_t first_ = 0;  // first frame of the region
  uint32_t length_ = 0;  // frames in the region
  uint32_t loopFrom_ = 0;  // where the loop starts, from the region's start
  uint64_t pos_ = 0;
  uint64_t step_ = 0;
  bool backwards_ = false;  // ping-pong's return trip

  float env_ = 0.0f;
  float attackStep_ = 0.0f;
  float decayCoef_ = 0.0f;
  float releaseCoef_ = 0.0f;

  // State-variable filter (Zavalishin's TPT form).
  float g_ = 0.0f, k_ = 2.0f, a1_ = 1.0f, a2_ = 0.0f, a3_ = 0.0f;
  float ic1_ = 0.0f, ic2_ = 0.0f;

  // An ADPCM sample's frames are read from one block at a time: frames windowFrom_ to
  // windowFrom_ + 255 of the sample, then the next block's first frame, so the two frames
  // between which a voice is reading are always both there. The block is decoded only as
  // far as the voice is about to read, so voices that started together don't all decode
  // a whole block in the same 2ms; the first decoded_ frames are there, and the decoder is
  // after them. The frame loop reads the window without checks: it stops for the window
  // to be readied only where prepareWindow() said, or where a loop jumps.
  static constexpr uint32_t kNoWindow = 0x80000000u;
  uint32_t windowFrom_ = kNoWindow;
  int decoded_ = 0;
  int valid_ = -1;
  int predictor_ = 0;
  int stepIndex_ = 0;
  int16_t window_[257];

  // Modulation, for a note whose sound has some. The gain moves in a straight line from
  // modGainFrom_ to modGainTo_ across each block.
  uint64_t baseStep_ = 0;
  Lfo lfo_;  // a Hit LFO's own
  uint32_t rng_ = 1;
  float fenv_ = 0.0f;
  float fenvCoef_ = 0.0f;  // per block
  float filterHz_ = 0.0f;  // as the filter was last set
  float modGainFrom_ = 1.0f;
  float modGainTo_ = 1.0f;
};

}  // namespace sistra
