#include "synth/synth.h"

#include <cmath>

namespace synth {
namespace {

constexpr float kMasterGain = 0.5f;

inline float softClip(float x) {
  if (x > 1.5f) return 1.0f;
  if (x < -1.5f) return -1.0f;
  return x - (4.0f / 27.0f) * x * x * x;
}

}  // namespace

void Synth::prepare(float sampleRate) {
  for (int i = 0; i < kVoices; ++i) {
    voices_[i].prepare(sampleRate, static_cast<uint32_t>(i + 1));
  }
  effects_.prepare(sampleRate);
}

void Synth::setPreset(const Preset& preset) {
  perString_ = preset.perString;
  for (int i = 0; i < kVoices; ++i) patches_[i] = preset.patches[i];
  effects_.set(preset.fx);
}

void Synth::updatePreset(const Preset& preset) {
  setPreset(preset);
  for (int i = 0; i < kVoices; ++i) {
    // A voice playing a part keeps the part's patch.
    if (voices_[i].active() && parts_[voices_[i].channel() & 15].used) continue;
    voices_[i].updatePatch(patchForString(i));
  }
}

const Patch& Synth::patchForString(int string) const {
  return perString_ ? patches_[string] : patches_[0];
}

void Synth::noteOnString(int string, uint8_t channel, uint8_t note, uint8_t velocity) {
  Voice& v = voices_[string];
  const Patch& patch = patchForString(string);
  // Hammer-ons and slides on a Mono patch glide rather than re-attack.
  const bool legato =
      patch.engine == Engine::Mono && patch.glideSeconds > 0.0f && v.active() && v.gateOn();
  v.trigger(patch, channel, note, velocity, channelBend_[channel & 15], legato, ++noteCounter_);
}

int Synth::pickPolyVoice(uint8_t channel, uint8_t note, int preferredVoice) const {
  for (const Voice& v : voices_) {
    if (v.active() && v.channel() == channel && v.note() == note) {
      return static_cast<int>(&v - voices_);
    }
  }
  if (!voices_[preferredVoice].active()) return preferredVoice;
  int oldestReleased = -1;
  int oldestHeld = -1;
  for (int i = 0; i < kVoices; ++i) {
    const Voice& v = voices_[i];
    if (!v.active()) return i;
    if (v.gateOn()) {
      if (oldestHeld < 0 || v.age() < voices_[oldestHeld].age()) oldestHeld = i;
    } else {
      if (oldestReleased < 0 || v.age() < voices_[oldestReleased].age()) oldestReleased = i;
    }
  }
  return oldestReleased >= 0 ? oldestReleased : oldestHeld;
}

int Synth::stealWithinChannel(uint8_t channel, int limit) const {
  int count = 0;
  int oldestReleased = -1;
  int oldestHeld = -1;
  for (int i = 0; i < kVoices; ++i) {
    const Voice& v = voices_[i];
    if (!v.active() || v.channel() != channel) continue;
    ++count;
    if (v.gateOn()) {
      if (oldestHeld < 0 || v.age() < voices_[oldestHeld].age()) oldestHeld = i;
    } else {
      if (oldestReleased < 0 || v.age() < voices_[oldestReleased].age()) oldestReleased = i;
    }
  }
  if (count < limit) return -1;
  return oldestReleased >= 0 ? oldestReleased : oldestHeld;
}

void Synth::noteOnMonoPart(uint8_t channel, uint8_t note, uint8_t velocity,
                           const Patch& patch) {
  // The channel keeps to one voice: its newest, gliding when the last note is still held.
  int index = -1;
  for (int i = 0; i < kVoices; ++i) {
    const Voice& v = voices_[i];
    if (!v.active() || v.channel() != channel) continue;
    if (index < 0 || v.age() > voices_[index].age()) index = i;
  }
  if (index < 0) index = pickPolyVoice(channel, note, 0);
  Voice& v = voices_[index];
  const bool legato = patch.glideSeconds > 0.0f && v.active() && v.gateOn() &&
                      v.channel() == channel;
  v.trigger(patch, channel, note, velocity, channelBend_[channel & 15], legato, ++noteCounter_);
  // Anything else left on the channel, from before the part was Mono, stops.
  for (Voice& other : voices_) {
    if (&other != &v && other.active() && other.channel() == channel && other.gateOn()) {
      other.release();
    }
  }
}

void Synth::noteOnPoly(uint8_t channel, uint8_t note, uint8_t velocity, int preferredVoice) {
  const Part& part = parts_[channel & 15];
  if (part.used) {
    if (part.patch.engine == Engine::Mono) {
      noteOnMonoPart(channel, note, velocity, part.patch);
      return;
    }
    int index = -1;
    // A repeated note takes over its own voice, as pickPolyVoice does.
    for (int i = 0; i < kVoices && index < 0; ++i) {
      const Voice& v = voices_[i];
      if (v.active() && v.channel() == channel && v.note() == note) index = i;
    }
    if (index < 0) index = stealWithinChannel(channel, part.maxVoices);
    if (index < 0) index = pickPolyVoice(channel, note, preferredVoice);
    voices_[index].trigger(part.patch, channel, note, velocity, channelBend_[channel & 15],
                           false, ++noteCounter_);
    return;
  }
  const Patch& patch = patches_[0];
  // A Mono patch stays monophonic when the pickup sends one channel.
  if (patch.engine == Engine::Mono) {
    noteOnString(0, channel, note, velocity);
    return;
  }
  Voice& v = voices_[pickPolyVoice(channel, note, preferredVoice)];
  v.trigger(patch, channel, note, velocity, channelBend_[channel & 15], false, ++noteCounter_);
}

void Synth::setPart(uint8_t channel, const Patch& patch, int maxVoices) {
  Part& part = parts_[channel & 15];
  part.used = true;
  part.patch = patch;
  part.maxVoices = static_cast<uint8_t>(maxVoices < 1 ? 1 : (maxVoices > kVoices ? kVoices
                                                                                  : maxVoices));
  for (Voice& v : voices_) {
    if (v.active() && v.channel() == (channel & 15)) v.updatePatch(patch);
  }
}

void Synth::clearPart(uint8_t channel) { parts_[channel & 15].used = false; }

void Synth::clearParts() {
  for (Part& part : parts_) part.used = false;
}

void Synth::noteOff(uint8_t channel, uint8_t note) {
  const bool held = (sustainMask_ >> (channel & 15)) & 1;
  for (Voice& v : voices_) {
    if (!v.active() || !v.gateOn() || v.channel() != channel || v.note() != note) continue;
    if (held) {
      v.setSustained(true);
    } else {
      v.release();
    }
  }
}

void Synth::sustain(uint8_t channel, bool on) {
  const uint16_t bit = static_cast<uint16_t>(1u << (channel & 15));
  if (on) {
    sustainMask_ |= bit;
    return;
  }
  sustainMask_ &= static_cast<uint16_t>(~bit);
  for (Voice& v : voices_) {
    if (v.active() && v.sustained() && v.channel() == channel) v.release();
  }
}

void Synth::bend(uint8_t channel, float semis) {
  channelBend_[channel & 15] = semis;
  for (Voice& v : voices_) {
    if (v.active() && v.channel() == channel) v.setBend(semis);
  }
}

void Synth::allNotesOff() {
  sustainMask_ = 0;
  for (Voice& v : voices_) {
    if (v.active()) v.release();
  }
}

void Synth::panic() {
  sustainMask_ = 0;
  for (float& b : channelBend_) b = 0.0f;
  for (Voice& v : voices_) v.silence();
  effects_.clear();
}

void Synth::renderBlock(float* out) {
  for (int n = 0; n < kBlockSize; ++n) out[n] = 0.0f;
  for (Voice& v : voices_) {
    v.setMod(mod_, brightness_);
    v.render(out);
  }
  effects_.process(out);
  for (int n = 0; n < kBlockSize; ++n) out[n] = softClip(out[n] * kMasterGain);
}

void Synth::renderBlock(int16_t* out) {
  float buffer[kBlockSize];
  renderBlock(buffer);
  for (int n = 0; n < kBlockSize; ++n) {
    out[n] = static_cast<int16_t>(buffer[n] * 32767.0f);
  }
}

int Synth::activeVoices() const {
  int count = 0;
  for (const Voice& v : voices_) count += v.active() ? 1 : 0;
  return count;
}

}  // namespace synth
