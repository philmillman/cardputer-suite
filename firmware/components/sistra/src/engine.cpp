#include "sistra/engine.h"

#include <cmath>
#include <cstring>

namespace sistra {
namespace {

// Soft above this level, so a pile-up of drum hits rounds off rather than cracks.
constexpr float kKnee = 0.75f;

float softClip(float x) {
  const float a = x < 0.0f ? -x : x;
  if (a <= kKnee) return x;
  // A rational tanh for the part over the knee, reaching 1 smoothly.
  const float over = (a - kKnee) / (1.0f - kKnee);
  const float t = over * (27.0f + over * over) / (27.0f + 9.0f * over * over);
  const float y = kKnee + (1.0f - kKnee) * (t > 1.0f ? 1.0f : t);
  return x < 0.0f ? -y : y;
}

}  // namespace

void Engine::prepare() {
  for (Voice& v : voices_) v.kill();
  for (int t = 0; t < kChannels; ++t) {
    gain_[t] = gainTarget_[t] = t == kPreview ? 1.0f : 0.7f;
    chokeGroup_[t] = 0;
  }
  delay_.clear();
  reverb_.clear();
  drive_.clear();
  setFx(fx_);
}

Voice* Engine::allocate() {
  Voice* idle = nullptr;
  for (Voice& v : voices_) {
    if (!v.active()) {
      idle = &v;
      break;
    }
  }
  if (idle) return idle;
  // All busy: take the oldest of the fading, then of the releasing, then of the rest. The
  // stolen voice is cut at once, which can click, but only when 24 notes are going.
  Voice* best = nullptr;
  int bestRank = 3;
  for (Voice& v : voices_) {
    const int rank = v.fading() ? 0 : (v.releasing() ? 1 : 2);
    if (!best || rank < bestRank || (rank == bestRank && v.order() < best->order())) {
      best = &v;
      bestRank = rank;
    }
  }
  best->kill();
  return best;
}

void Engine::setTrackLfo(int track, LfoShape shape, LfoTrigger trigger, float hz) {
  if (track < 0 || track >= kTracks) return;
  TrackLfo& t = lfos_[track];
  t.shape = shape;
  t.trigger = trigger;
  t.hz = hz;
}

void Engine::shake() {
  for (TrackLfo& t : lfos_) {
    if (t.trigger == LfoTrigger::Shake) t.lfo.restart(rng_);
  }
}

void Engine::restartLfos() {
  for (TrackLfo& t : lfos_) {
    if (t.trigger == LfoTrigger::Free) t.lfo.restart(rng_);
  }
}

float Engine::startOffset(int track, const VoiceMod& m) const {
  // A Hit LFO starts its cycle with the hit, so it reads its shape's start.
  float lfo = 0.0f;
  if (m.trigger == LfoTrigger::Hit) {
    lfo = Lfo{}.value(m.shape);
  } else if (track >= 0 && track < kTracks) {
    lfo = lfos_[track].value;
  }
  ModOffsets o;
  if (m.lfoTarget == ModTarget::Start) o.add(ModTarget::Start, lfo * VoiceMod::depth(m.lfoDepth));
  if (m.tiltXTarget == ModTarget::Start) {
    o.add(ModTarget::Start, tiltX_ * VoiceMod::depth(m.tiltXDepth));
  }
  if (m.tiltYTarget == ModTarget::Start) {
    o.add(ModTarget::Start, tiltY_ * VoiceMod::depth(m.tiltYDepth));
  }
  return o.start;
}

void Engine::noteOn(int track, const VoiceParams& given, uint8_t note, int offset,
                    int chokeGroup, int poly) {
  if (track < 0 || track >= kChannels) return;
  VoiceParams moved;
  const VoiceParams* params = &given;
  if (given.mod.movesStart()) {
    moved = given;
    const float start = moved.start + startOffset(track, moved.mod);
    moved.start = start < 0.0f ? 0.0f : (start > 1.0f ? 1.0f : start);
    params = &moved;
  }
  chokeGroup_[track] = static_cast<int8_t>(chokeGroup);
  if (chokeGroup > 0) {
    for (Voice& v : voices_) {
      if (v.active() && v.track() != track && chokeGroup_[v.track()] == chokeGroup) {
        v.fade(offset);
      }
    }
  }
  if (poly <= 1) {
    for (Voice& v : voices_) {
      if (v.active() && v.track() == track) v.fade(offset);
    }
  } else {
    // Keep at most `poly` notes: fade the oldest ones that aren't already going.
    for (;;) {
      int sounding = 0;
      Voice* oldest = nullptr;
      for (Voice& v : voices_) {
        if (!v.active() || v.track() != track || v.fading()) continue;
        ++sounding;
        if (!oldest || v.order() < oldest->order()) oldest = &v;
      }
      if (sounding < poly || !oldest) break;
      oldest->fade(offset);
    }
  }
  Voice* v = allocate();
  v->start(*params, track, note, ++order_, offset);
}

void Engine::noteOff(int track, uint8_t note, int offset) {
  for (Voice& v : voices_) {
    if (v.active() && v.track() == track && (note == kAnyNote || v.note() == note)) {
      v.release(offset);
    }
  }
}

void Engine::fadeTrack(int track, int offset) {
  for (Voice& v : voices_) {
    if (v.active() && v.track() == track) v.fade(offset);
  }
}

void Engine::fadeAll() {
  for (Voice& v : voices_) {
    if (v.active()) v.fade(0);
  }
}

void Engine::killAll() {
  for (Voice& v : voices_) v.kill();
}

void Engine::setTrackCutoff(int track, float hz, float resonance) {
  for (Voice& v : voices_) {
    if (v.active() && v.track() == track) v.setCutoff(hz, resonance);
  }
}

void Engine::setTrackGain(int track, float gain) {
  if (track >= 0 && track < kChannels) gainTarget_[track] = gain;
}

void Engine::setFx(const FxParams& fx) {
  fx_ = fx;
  delay_.set(fx.delayFrames, fx.delayFeedback, fx.delayTone);
  reverb_.set(fx.reverbSize, fx.reverbDecay, fx.reverbDamp);
}

void Engine::render(float* out) {
  float dry[kBlockFrames] = {};
  float delaySend[kBlockFrames] = {};
  float reverbSend[kBlockFrames] = {};
  float next[kChannels];
  for (int t = 0; t < kChannels; ++t) {
    // About 10ms to settle, so mutes and level changes don't click.
    next[t] = gain_[t] + (gainTarget_[t] - gain_[t]) * 0.2f;
    if (std::fabs(next[t] - gainTarget_[t]) < 1e-4f) next[t] = gainTarget_[t];
  }
  // The tracks' shared LFOs, then each modulated voice's next block.
  constexpr float kBlockSeconds = static_cast<float>(kBlockFrames) / static_cast<float>(kSampleRate);
  for (TrackLfo& t : lfos_) {
    if (t.hz <= 0.0f) continue;
    t.value = t.lfo.value(t.shape);
    t.lfo.advance(t.hz * kBlockSeconds, rng_);
  }
  for (Voice& v : voices_) {
    if (!v.active()) continue;
    const int t = v.track();
    if (v.modulated()) v.modulate(t < kTracks ? lfos_[t].value : 0.0f, tiltX_, tiltY_);
    v.render(dry, delaySend, reverbSend, gain_[t], next[t]);
  }
  for (int t = 0; t < kChannels; ++t) gain_[t] = next[t];

  float delayOut[kBlockFrames];
  float reverbOut[kBlockFrames];
  delay_.process(delaySend, delayOut);
  // Echoes go into the reverb too, so they sit in the same room.
  for (int n = 0; n < kBlockFrames; ++n) reverbSend[n] += delayOut[n] * fx_.delayReturn * 0.3f;
  reverb_.process(reverbSend, reverbOut);
  float mix[kBlockFrames];
  for (int n = 0; n < kBlockFrames; ++n) {
    mix[n] = dry[n] + delayOut[n] * fx_.delayReturn + reverbOut[n] * fx_.reverbReturn;
  }
  // The whole mix, echoes and room too, so a crushed reverb tail stays crushed.
  if (fx_.drive > 0.0f || fx_.grit > 0.0f) drive_.process(mix, kBlockFrames, fx_.drive, fx_.grit);
  for (int n = 0; n < kBlockFrames; ++n) {
    float y = mix[n] * fx_.master;
    y = softClip(y);
    const float a = y < 0.0f ? -y : y;
    if (a > peak_) peak_ = a;
    out[n] = y;
  }
}

void Engine::render(int16_t* out) {
  float block[kBlockFrames];
  render(block);
  for (int n = 0; n < kBlockFrames; ++n) {
    out[n] = static_cast<int16_t>(std::lrintf(block[n] * 32767.0f));
  }
}

int Engine::activeVoices() const {
  int n = 0;
  for (const Voice& v : voices_) n += v.active() ? 1 : 0;
  return n;
}

float Engine::playhead(int track) const {
  const Voice* newest = nullptr;
  for (const Voice& v : voices_) {
    if (v.active() && !v.fading() && v.track() == track &&
        (!newest || v.order() > newest->order())) {
      newest = &v;
    }
  }
  return newest ? newest->position() : -1.0f;
}

float Engine::takePeak() {
  const float p = peak_;
  peak_ = 0.0f;
  return p;
}

}  // namespace sistra
