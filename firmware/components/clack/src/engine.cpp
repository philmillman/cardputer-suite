#include "clack/engine.h"

#include <cmath>
#include <cstring>

namespace clack {
namespace {

constexpr float kPercent = 0.01f;
constexpr int kClickFrames = 900;
// Below this a bus with no voices has finished ringing: -90dB.
constexpr float kSilent = 3e-5f;

float unit(int percent) { return static_cast<float>(percent) * kPercent; }
float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
// A fader: 75 is unity, 100 is +5dB, and it falls away towards 0.
float fader(int percent) {
  const float x = static_cast<float>(percent) / 75.0f;
  return x * x;
}
float cutoffHz(float position) { return 60.0f * std::exp2f(position * 7.9f); }

// Straight up to -2.5dB, then rounding off to full scale.
float softClip(float x) {
  constexpr float kKnee = 0.75f;
  if (x > kKnee) return kKnee + (1.0f - kKnee) * synth::Drive::shape((x - kKnee) / (1.0f - kKnee));
  if (x < -kKnee) return -kKnee + (1.0f - kKnee) * synth::Drive::shape((x + kKnee) / (1.0f - kKnee));
  return x;
}

}  // namespace

void Engine::prepare() { clear(); }

void Engine::clear() {
  for (Voice& v : voices_) v.kill();
  for (Bus& b : buses_) {
    b.crush.clear();
    b.filter.clear();
    b.resonator.clear();
    b.gain = b.target;
    b.busy = false;
  }
  echo_.clear();
  reverb_.clear();
  crush_.clear();
  sweep_.clear();
  punch_.clear();
  clickLeft_ = 0;
}

void Engine::fadeAll() {
  for (Voice& v : voices_) v.fade();
}

void Engine::setLoop(int loop, const Params& params) {
  Bus& b = buses_[loop];
  const auto get = [&](LoopParam p) { return params.get(loop, p); };
  b.target = fader(get(LoopParam::Level));
  b.drive = unit(get(LoopParam::Drive));
  b.grit = unit(get(LoopParam::Grit));
  b.echo = unit(get(LoopParam::Echo));
  b.reverb = unit(get(LoopParam::Reverb));
  b.filter.set(static_cast<FilterKind>(get(LoopParam::Filter)), cutoffHz(unit(get(LoopParam::Cutoff))),
               unit(get(LoopParam::Resonance)));
  const float ring = unit(get(LoopParam::Ring));
  if (ring > 0.0f) {
    // Off, its line isn't kept up, so it starts from nothing.
    if (b.ring == 0.0f) b.resonator.clear();
    b.resonator.set(440.0f * speedForSemitones(static_cast<float>(get(LoopParam::RingNote) - 69)),
                    unit(get(LoopParam::RingDecay)));
  }
  b.ring = ring;
}

void Engine::setMaster(const Params& params, float framesPerBeat, float tilt) {
  const auto get = [&](SongParam p) { return unit(params.get(p)); };
  const TiltTo to = static_cast<TiltTo>(params.get(SongParam::TiltTo));
  const auto moved = [&](SongParam p, TiltTo target) {
    return clampf(get(p) + (to == target ? tilt : 0.0f), 0.0f, 1.0f);
  };
  static constexpr float kEchoBeats[] = {0.125f, 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f};
  float echo = framesPerBeat * kEchoBeats[params.get(SongParam::EchoTime)];
  // A slow song's echoes come twice as often once they don't fit.
  while (echo > static_cast<float>(sistra::Delay::kCapacity - 8)) echo *= 0.5f;
  echo_.set(echo, get(SongParam::EchoRepeats), get(SongParam::EchoTone));
  echoLevel_ = moved(SongParam::EchoLevel, TiltTo::Echo);
  reverb_.set(get(SongParam::ReverbSize), get(SongParam::ReverbDecay), 0.4f);
  reverbLevel_ = moved(SongParam::ReverbLevel, TiltTo::Reverb);
  drive_ = moved(SongParam::Drive, TiltTo::Drive);
  grit_ = moved(SongParam::Grit, TiltTo::Grit);
  levelTarget_ = fader(params.get(SongParam::Level));

  const float sweep = clampf(get(SongParam::Sweep) + (to == TiltTo::Sweep ? tilt : 0.0f), -1.0f, 1.0f);
  if (sweep < -0.01f) {
    sweep_.set(FilterKind::Low, 14000.0f * std::exp2f(sweep * 7.0f), 0.35f);
  } else if (sweep > 0.01f) {
    sweep_.set(FilterKind::High, 30.0f * std::exp2f(sweep * 7.5f), 0.35f);
  } else {
    sweep_.set(FilterKind::Off, 1000.0f, 0.0f);
  }
  static constexpr float kPunchBeats[] = {0.125f, 0.25f, 0.5f, 1.0f};
  punchFrames_ = static_cast<int>(framesPerBeat * kPunchBeats[params.get(SongParam::PunchSize)]);
  punch_.set(punchKind_, punchFrames_);
}

void Engine::setPunch(Punch punch) {
  punchKind_ = punch;
  punch_.set(punch, punchFrames_);
}

void Engine::play(int loop, const Take& take, float speed, float gain, int offset) {
  Voice* free = nullptr;
  Voice* oldest = nullptr;
  int active = 0;
  for (Voice& v : voices_) {
    if (!v.active()) {
      free = &v;
      continue;
    }
    ++active;
    if (!oldest || static_cast<int32_t>(v.order() - oldest->order()) < 0) oldest = &v;
  }
  if (active >= kVoices && oldest) oldest->fade();
  if (!free) free = oldest;
  free->start(take, speed, gain, loop, offset, ++order_);
}

void Engine::click(bool accent, int offset) {
  clickOffset_ = offset < 0 ? 0 : (offset >= kBlockFrames ? kBlockFrames - 1 : offset);
  clickLeft_ = kClickFrames;
  clickPhase_ = 0.0f;
  clickStep_ = (accent ? 1760.0f : 1174.7f) * 6.2831853f / static_cast<float>(kSampleRate);
}

void Engine::render(float* out) {
  float dry[kBlockFrames] = {};
  float echoIn[kBlockFrames] = {};
  float reverbIn[kBlockFrames] = {};
  float work[kBlockFrames];
  constexpr float kPerFrame = 1.0f / static_cast<float>(kBlockFrames);

  for (int l = 0; l < kLoops; ++l) {
    Bus& b = buses_[l];
    bool voiced = false;
    for (Voice& v : voices_) voiced |= v.active() && v.bus() == l;
    if (!voiced && !b.busy) {
      b.gain = b.target;
      continue;
    }
    std::memset(work, 0, sizeof(work));
    for (Voice& v : voices_) {
      if (v.active() && v.bus() == l) v.render(work);
    }
    if (b.drive > 0.0f || b.grit > 0.0f) b.crush.process(work, kBlockFrames, b.drive, b.grit);
    b.filter.process(work);
    if (b.ring > 0.0f) b.resonator.process(work, b.ring);

    float gain = b.gain;
    const float slope = (b.target - gain) * kPerFrame;
    float peak = 0.0f;
    for (int n = 0; n < kBlockFrames; ++n) {
      const float s = work[n] * gain;
      gain += slope;
      const float size = s < 0.0f ? -s : s;
      if (size > peak) peak = size;
      dry[n] += s;
      echoIn[n] += s * b.echo;
      reverbIn[n] += s * b.reverb;
    }
    b.gain = b.target;
    if (peak > b.peak.load(std::memory_order_relaxed)) b.peak.store(peak, std::memory_order_relaxed);
    // Judged before the volume, so a loop turned right down still finishes ringing.
    if (!voiced) {
      float left = 0.0f;
      for (int n = 0; n < kBlockFrames; ++n) left = std::fmax(left, std::fabs(work[n]));
      b.busy = left > kSilent;
      if (!b.busy) {
        b.filter.clear();
        b.resonator.clear();
      }
    } else {
      b.busy = true;
    }
  }

  float wet[kBlockFrames];
  echo_.process(echoIn, wet);
  for (int n = 0; n < kBlockFrames; ++n) {
    dry[n] += wet[n] * echoLevel_;
    reverbIn[n] += wet[n] * echoLevel_ * 0.25f;
  }
  reverb_.process(reverbIn, wet);
  for (int n = 0; n < kBlockFrames; ++n) dry[n] += wet[n] * reverbLevel_;

  if (drive_ > 0.0f || grit_ > 0.0f) crush_.process(dry, kBlockFrames, drive_, grit_);
  sweep_.process(dry);
  punch_.process(dry);

  if (clickLeft_ > 0) {
    int n = clickOffset_;
    clickOffset_ = 0;
    for (; n < kBlockFrames && clickLeft_ > 0; ++n, --clickLeft_) {
      const float level = static_cast<float>(clickLeft_) / static_cast<float>(kClickFrames);
      dry[n] += std::sin(clickPhase_) * level * level * 0.25f;
      clickPhase_ += clickStep_;
    }
  }

  const float slope = (levelTarget_ - level_) * kPerFrame;
  for (int n = 0; n < kBlockFrames; ++n) {
    out[n] = softClip(dry[n] * level_);
    level_ += slope;
  }
  level_ = levelTarget_;
}

void Engine::render(int16_t* out) {
  float mix[kBlockFrames];
  render(mix);
  for (int n = 0; n < kBlockFrames; ++n) out[n] = static_cast<int16_t>(mix[n] * 32767.0f);
}

int Engine::activeVoices() const {
  int n = 0;
  for (const Voice& v : voices_) n += v.active() ? 1 : 0;
  return n;
}

float Engine::takePeak(int loop) {
  return buses_[loop].peak.exchange(0.0f, std::memory_order_relaxed);
}

}  // namespace clack
