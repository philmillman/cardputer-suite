#pragma once
#include <cstdint>

#include "sistra/audio.h"
#include "sistra/effects.h"
#include "sistra/voice.h"
#include "synth/drive.h"

namespace sistra {

struct FxParams {
  float delayFrames = 12000.0f;
  float delayFeedback = 0.4f;
  float delayTone = 0.5f;
  float delayReturn = 0.7f;
  float reverbSize = 0.6f;
  float reverbDecay = 0.7f;
  float reverbDamp = 0.4f;
  float reverbReturn = 0.7f;
  float master = 0.8f;
  float drive = 0.0f;  // 0..1, saturation on the whole mix (synth/drive.h)
  float grit = 0.0f;   // 0..1, fewer samples and fewer bits after it
};

// The voices, the two send effects and the mix, run by the audio task one block at a time.
// Nothing in here allocates or waits.
class Engine {
 public:
  static constexpr int kVoices = 24;
  static constexpr uint8_t kAnyNote = 0xFF;
  // One more than the tracks: samples heard on their own, from the Samples page.
  static constexpr int kPreview = kTracks;
  static constexpr int kChannels = kTracks + 1;

  void prepare();

  // Plays `params` on `track` at `offset` frames into the next block. A track in a choke
  // group cuts off every other track in its group; a track with `poly` 1 cuts off its own
  // last note, and with more keeps that many going.
  void noteOn(int track, const VoiceParams& params, uint8_t note, int offset, int chokeGroup,
              int poly);
  void noteOff(int track, uint8_t note, int offset);
  void fadeTrack(int track, int offset = 0);
  void fadeAll();
  // Stops every voice at once, for when the pool is about to be written.
  void killAll();
  // Cuts the cutoff of a track's sounding notes, for a live tweak.
  void setTrackCutoff(int track, float hz, float resonance);

  // The track's level after mute and solo; it glides there over a few blocks.
  void setTrackGain(int track, float gain);

  // The track's shared LFO, which its Free and Shake hits follow. A rate of 0 stops it.
  void setTrackLfo(int track, LfoShape shape, LfoTrigger trigger, float hz);
  // The board's tilt, -1..1, for the next block.
  void setMotion(float tiltX, float tiltY) {
    tiltX_ = tiltX;
    tiltY_ = tiltY;
  }
  // Starts the Shake LFOs' cycles again.
  void shake();
  // Starts every Free LFO's cycle again, so they line up with the pattern.
  void restartLfos();
  void setFx(const FxParams& fx);

  // One block, mixed and clipped softly.
  void render(float* out);
  void render(int16_t* out);

  int activeVoices() const;
  const Voice& voice(int index) const { return voices_[index]; }
  // Where the newest sounding note on `track` is, 0..1 of its sample, or -1.
  float playhead(int track) const;
  // The loudest output frame since the last call, 0..1.
  float takePeak();

 private:
  Voice* allocate();

  // What a track's shared LFO reads now, for a hit starting.
  float startOffset(int track, const VoiceMod& mod) const;

  struct TrackLfo {
    LfoShape shape = LfoShape::Sine;
    LfoTrigger trigger = LfoTrigger::Free;
    float hz = 0.0f;
    Lfo lfo;
    float value = 0.0f;
  };

  Voice voices_[kVoices];
  TrackLfo lfos_[kTracks];
  float tiltX_ = 0.0f;
  float tiltY_ = 0.0f;
  uint32_t rng_ = 0x2545F491u;
  uint32_t order_ = 0;
  int8_t chokeGroup_[kChannels] = {};
  float gain_[kChannels] = {};
  float gainTarget_[kChannels] = {};
  FxParams fx_;
  Delay delay_;
  Reverb reverb_;
  synth::Drive drive_;
  float peak_ = 0.0f;
};

}  // namespace sistra
