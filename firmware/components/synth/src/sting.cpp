#include "synth/sting.h"

#include <algorithm>
#include <cmath>

namespace synth {
namespace {

constexpr float kPi = 3.14159265f;

// The voice at one moment. Between frames, everything glides in a straight line.
struct Frame {
  float t;      // seconds
  float pitch;  // the top note, Hz
  float chord;  // 0 is E-flat major, 1 is C major
  float voice;  // loudness of the buzz, 0..1
  float f1, f2, f3;  // formants, Hz
  float b1, b2, b3;  // their bandwidths, Hz
};

// The chords under the top note, in semitones below it. "Bay" is E-flat major with B-flat4
// on top; "Mud" is C major with C5 on top. Between them, E-flat rises to E, G holds, B-flat
// rises to C and the bass falls from E-flat to C.
constexpr float kChordA[3] = {-3.0f, -7.0f, -19.0f};  // G4, E-flat4, E-flat3
constexpr float kChordB[3] = {-5.0f, -8.0f, -24.0f};  // G4, E4, C3
constexpr float kChordLevels[3] = {0.55f, 0.50f, 0.40f};

// "Bay", scooping up into its chord, then "Mud", reached through the hum of the M and held
// with vibrato.
constexpr Frame kFrames[] = {
    // B: lips closed, a low hum behind them.
    {0.000f, 425.0f, 0.0f, 0.00f, 200.0f, 900.0f, 2200.0f, 80.0f, 120.0f, 200.0f},
    {0.040f, 432.0f, 0.0f, 0.18f, 200.0f, 900.0f, 2200.0f, 80.0f, 120.0f, 200.0f},
    {0.062f, 440.0f, 0.0f, 0.20f, 220.0f, 1000.0f, 2250.0f, 80.0f, 120.0f, 200.0f},
    // Lips open into "ay": e, sliding toward i.
    {0.080f, 450.0f, 0.0f, 0.65f, 420.0f, 1550.0f, 2400.0f, 70.0f, 100.0f, 160.0f},
    {0.110f, 466.2f, 0.0f, 1.00f, 540.0f, 1850.0f, 2500.0f, 60.0f, 90.0f, 150.0f},
    {0.220f, 466.2f, 0.0f, 1.00f, 480.0f, 1980.0f, 2600.0f, 60.0f, 90.0f, 150.0f},
    {0.300f, 466.2f, 0.0f, 0.90f, 400.0f, 2150.0f, 2750.0f, 60.0f, 100.0f, 160.0f},
    // M: lips close again, and the hum carries the chord across.
    {0.330f, 470.0f, 0.1f, 0.55f, 300.0f, 1500.0f, 2400.0f, 70.0f, 200.0f, 300.0f},
    {0.350f, 478.0f, 0.2f, 0.60f, 270.0f, 1000.0f, 2200.0f, 60.0f, 260.0f, 360.0f},
    {0.420f, 515.0f, 0.9f, 0.65f, 270.0f, 1000.0f, 2200.0f, 60.0f, 260.0f, 360.0f},
    // "u", as in mud, held.
    {0.470f, 523.3f, 1.0f, 1.00f, 640.0f, 1190.0f, 2390.0f, 70.0f, 100.0f, 160.0f},
    {0.900f, 523.3f, 1.0f, 0.88f, 640.0f, 1190.0f, 2390.0f, 70.0f, 100.0f, 160.0f},
    // D: the tongue moves up to the ridge behind the teeth, and the sound stops.
    {0.960f, 523.3f, 1.0f, 0.55f, 420.0f, 1600.0f, 2600.0f, 70.0f, 110.0f, 170.0f},
    {1.000f, 523.3f, 1.0f, 0.00f, 300.0f, 1700.0f, 2600.0f, 80.0f, 120.0f, 200.0f},
};
constexpr int kFrameCount = static_cast<int>(sizeof(kFrames) / sizeof(kFrames[0]));

// The release of each plosive: a short puff of noise, low for B and high for D.
struct Burst {
  float start, length, level, freq;
};
constexpr Burst kBursts[] = {
    {0.062f, 0.012f, 0.15f, 900.0f},
    {1.000f, 0.014f, 0.06f, 3600.0f},
};

constexpr float kBreath = 0.025f;
constexpr float kVoiceGain = 0.075f;  // the formant chain has a lot of gain at its peaks
constexpr float kReverbMix = 0.30f;
constexpr float kOutputGain = 1.0f;

Frame frameAt(float t) {
  if (t <= kFrames[0].t) return kFrames[0];
  for (int i = 1; i < kFrameCount; ++i) {
    if (t <= kFrames[i].t) {
      const Frame& a = kFrames[i - 1];
      const Frame& b = kFrames[i];
      const float u = (t - a.t) / (b.t - a.t);
      auto mix = [u](float x, float y) { return x + (y - x) * u; };
      return {t,
              mix(a.pitch, b.pitch),
              mix(a.chord, b.chord),
              mix(a.voice, b.voice),
              mix(a.f1, b.f1),
              mix(a.f2, b.f2),
              mix(a.f3, b.f3),
              mix(a.b1, b.b1),
              mix(a.b2, b.b2),
              mix(a.b3, b.b3)};
    }
  }
  Frame last = kFrames[kFrameCount - 1];
  last.voice = 0.0f;
  return last;
}

// Band-limiting correction for a saw's edge.
float polyBlep(float t, float dt) {
  if (t < dt) {
    const float x = t / dt;
    return x + x - x * x - 1.0f;
  }
  if (t > 1.0f - dt) {
    const float x = (t - 1.0f) / dt;
    return x * x + x + x + 1.0f;
  }
  return 0.0f;
}

}  // namespace

void StartupSting::Resonator::set(float freq, float bandwidth, float sampleRate) {
  // A Klatt resonator: a two-pole filter with a gain of 1 at DC, so a chain of them
  // shapes the spectrum like a vocal tract.
  const float r = std::exp(-kPi * bandwidth / sampleRate);
  c = -r * r;
  b = 2.0f * r * std::cos(2.0f * kPi * freq / sampleRate);
  a = 1.0f - b - c;
}

float StartupSting::Comb::process(float x, float feedback, float damping) {
  const float out = buffer[index];
  damp = out * (1.0f - damping) + damp * damping;
  buffer[index] = x + damp * feedback;
  if (++index >= length) index = 0;
  return out;
}

float StartupSting::Allpass::process(float x) {
  const float delayed = buffer[index];
  const float out = delayed - x;
  buffer[index] = x + delayed * 0.5f;
  if (++index >= length) index = 0;
  return out;
}

float StartupSting::noise() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return static_cast<float>(rng_ >> 8) / 8388608.0f - 1.0f;
}

void StartupSting::prepare(float sampleRate) {
  sampleRate_ = sampleRate;
  sample_ = 0;
  // The classic Freeverb tunings, scaled from 44.1kHz.
  const int combs[4] = {1116, 1188, 1277, 1356};
  const int allpasses[2] = {556, 441};
  const float scale = sampleRate / 44100.0f;
  for (int i = 0; i < 4; ++i) {
    combs_[i].length = std::min(static_cast<int>(static_cast<float>(combs[i]) * scale), Comb::kMax);
  }
  for (int i = 0; i < 2; ++i) {
    allpasses_[i].length =
        std::min(static_cast<int>(static_cast<float>(allpasses[i]) * scale), Allpass::kMax);
  }
  formant_[3].set(3300.0f, 250.0f, sampleRate_);
}

bool StartupSting::render(float* out) {
  const float end = kSeconds * sampleRate_;
  if (static_cast<float>(sample_) >= end) return false;

  for (int n = 0; n < kBlockSize; ++n) {
    const float t = static_cast<float>(sample_) / sampleRate_;
    const Frame f = frameAt(t);
    // The vocal tract moves slowly enough that it only needs retuning every 16 samples.
    if ((sample_ & 15) == 0) {
      formant_[0].set(f.f1, f.b1, sampleRate_);
      formant_[1].set(f.f2, f.b2, sampleRate_);
      formant_[2].set(f.f3, f.b3, sampleRate_);
      for (int i = 0; i < 3; ++i) {
        const float semitones = kChordA[i] + (kChordB[i] - kChordA[i]) * f.chord;
        ratios_[i + 1] = std::exp2(semitones / 12.0f);
      }
    }

    // Vibrato grows in on the held note.
    const float depth = 0.014f * std::min(1.0f, std::max(0.0f, (t - 0.55f) / 0.3f));
    vibratoPhase_ += 5.6f / sampleRate_;
    if (vibratoPhase_ >= 1.0f) vibratoPhase_ -= 1.0f;
    const float pitch = f.pitch * (1.0f + depth * std::sin(2.0f * kPi * vibratoPhase_));

    // The buzz: the top note and the chord under it, all band-limited saws.
    const float levels[4] = {1.0f, kChordLevels[0], kChordLevels[1], kChordLevels[2]};
    float buzz = 0.0f;
    for (int i = 0; i < 4; ++i) {
      const float dt = pitch * ratios_[i] / sampleRate_;
      buzz += levels[i] * (2.0f * phase_[i] - 1.0f - polyBlep(phase_[i], dt));
      phase_[i] += dt;
      if (phase_[i] >= 1.0f) phase_[i] -= 1.0f;
    }
    tilt_ += 0.55f * (buzz - tilt_);
    float source = f.voice * (tilt_ + kBreath * noise());

    float voiced = source;
    for (Resonator& r : formant_) voiced = r.process(voiced);

    float burst = 0.0f;
    for (const Burst& b : kBursts) {
      if (t >= b.start && t < b.start + b.length) {
        // A sharp attack that dies away across the burst.
        const float u = (t - b.start) / b.length;
        burst_.set(b.freq, 700.0f, sampleRate_);
        burst = b.level * (1.0f - u) * burst_.process(noise() * 2.0f);
      }
    }

    const float dry = voiced * kVoiceGain + burst;
    float wet = 0.0f;
    for (Comb& c : combs_) wet += c.process(dry, 0.80f, 0.3f);
    wet *= 0.25f;
    for (Allpass& a : allpasses_) wet = a.process(wet);

    // The synth's own soft clip: straight until near full scale, then a gentle bend.
    const float x = std::clamp((dry + kReverbMix * wet) * kOutputGain, -1.5f, 1.5f);
    out[n] = x - (4.0f / 27.0f) * x * x * x;
    ++sample_;
  }
  return true;
}

}  // namespace synth
