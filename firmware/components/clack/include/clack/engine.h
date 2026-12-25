#pragma once
#include <atomic>
#include <cstdint>

#include "clack/audio.h"
#include "clack/effects.h"
#include "clack/params.h"
#include "clack/voice.h"
#include "sistra/effects.h"
#include "synth/drive.h"

namespace clack {

// The voices, each loop's effects, the shared echo and reverb and the master effects, run by
// the audio task a block at a time. Nothing in here allocates or waits.
//
//   voices > a bus per loop: drive, grit, filter, resonator, volume > mix > drive, grit,
//   sweep, punch-ins, volume. Echo and reverb take a send from each bus.
class Engine {
 public:
  static constexpr int kVoices = 24;

  void prepare();
  // Takes a loop's settings. The volume glides there.
  void setLoop(int loop, const Params& params);
  // The song's settings, with the beat's length for the echo and punch-ins, and the tilt's
  // offset to whatever it's set to move.
  void setMaster(const Params& params, float framesPerBeat, float tilt);
  void setPunch(Punch punch);

  void play(int loop, const Take& take, float speed, float gain, int offset);
  // The metronome, straight to the output.
  void click(bool accent, int offset);
  void fadeAll();
  // Silence at once: voices, echoes, ringing and all.
  void clear();

  void render(float* out);
  void render(int16_t* out);

  int activeVoices() const;
  // The loudest a loop has been since the last call, 0..1. For the screens, from any task.
  float takePeak(int loop);

 private:
  struct Bus {
    synth::Drive crush;
    Filter filter;
    Resonator resonator;
    float drive = 0.0f;
    float grit = 0.0f;
    float ring = 0.0f;
    float echo = 0.0f;
    float reverb = 0.0f;
    float gain = 0.0f;
    float target = 0.0f;
    std::atomic<float> peak{0.0f};
    bool busy = false;  // something is playing or still ringing
  };

  Voice voices_[kVoices + 4];  // the extra ones fade out what a new note pushed aside
  uint32_t order_ = 0;
  Bus buses_[kLoops];
  sistra::Delay echo_;
  sistra::Reverb reverb_;
  synth::Drive crush_;
  Filter sweep_;
  PunchIn punch_;
  Punch punchKind_ = Punch::None;
  int punchFrames_ = 4000;
  float echoLevel_ = 0.0f;
  float reverbLevel_ = 0.0f;
  float drive_ = 0.0f;
  float grit_ = 0.0f;
  float level_ = 0.0f;
  float levelTarget_ = 0.0f;
  int clickOffset_ = -1;
  int clickLeft_ = 0;
  float clickPhase_ = 0.0f;
  float clickStep_ = 0.0f;
};

}  // namespace clack
