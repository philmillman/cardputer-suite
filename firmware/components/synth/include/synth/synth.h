#pragma once
#include <cstdint>

#include "synth/effects.h"
#include "synth/patch.h"
#include "synth/voice.h"

namespace synth {

// Six voices plus effects. Not thread safe: call everything from the audio
// task, and pass MIDI across cores through midi::SpscQueue.
//
// Poly notes can also be multitimbral: a channel given a part plays that part's patch, and
// uses at most its share of the six voices. The effects are shared by every part.
class Synth {
 public:
  void prepare(float sampleRate);
  void setPreset(const Preset& preset);
  // The same preset with changed settings: notes keep sounding and take the change, and
  // the effects keep their tails.
  void updatePreset(const Preset& preset);

  // string 0-5 uses that string's dedicated voice and replaces whatever it was
  // playing, the way a real string does.
  void noteOnString(int string, uint8_t channel, uint8_t note, uint8_t velocity);
  // Takes `preferredVoice` if free, then any free voice, then steals the oldest
  // released and then oldest held.
  // A channel with a part plays that part's patch, and steals from itself once it has
  // `maxVoices` sounding; any other channel plays the preset's first patch.
  void noteOnPoly(uint8_t channel, uint8_t note, uint8_t velocity, int preferredVoice = 0);
  // Gives a channel its own patch for poly notes. Notes already sounding on it take the
  // change, as updatePreset does.
  void setPart(uint8_t channel, const Patch& patch, int maxVoices = kVoices);
  void clearPart(uint8_t channel);
  void clearParts();
  bool hasPart(uint8_t channel) const { return parts_[channel & 15].used; }
  void noteOff(uint8_t channel, uint8_t note);
  void sustain(uint8_t channel, bool on);
  void bend(uint8_t channel, float semis);
  void setModWheel(float wheel) { mod_ = wheel; }
  void setBrightness(float octaves) { brightness_ = octaves; }
  void allNotesOff();
  void panic();  // immediate silence, including effects tails

  // Writes kBlockSize samples in -1..1.
  void renderBlock(float* out);
  void renderBlock(int16_t* out);

  int activeVoices() const;
  const Voice& voice(int i) const { return voices_[i]; }

 private:
  const Patch& patchForString(int string) const;
  int pickPolyVoice(uint8_t channel, uint8_t note, int preferredVoice) const;
  // The oldest voice on `channel`, released ones first, or -1 when it has fewer than
  // `limit` sounding.
  int stealWithinChannel(uint8_t channel, int limit) const;
  void noteOnMonoPart(uint8_t channel, uint8_t note, uint8_t velocity, const Patch& patch);

  struct Part {
    bool used = false;
    uint8_t maxVoices = kVoices;
    Patch patch;
  };

  Voice voices_[kVoices];
  Patch patches_[kVoices];
  Part parts_[16];
  bool perString_ = false;
  Effects effects_;
  float channelBend_[16] = {};
  uint16_t sustainMask_ = 0;
  uint32_t noteCounter_ = 0;
  float mod_ = 0.0f;
  float brightness_ = 0.0f;
};

}  // namespace synth
