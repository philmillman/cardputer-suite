#include "seq/project_io.h"

#include <cstring>

#include "seq/binary_io.h"
#include "synth/preset_io.h"

namespace seq {
namespace {

constexpr uint8_t kMagic[4] = {'B', 'M', 'S', 'Q'};
// 2 added each track's synth sound. Version 1 files still load, with every track on the
// project's one synth preset.
// 3 added user preset sounds and effects, copied into the project.
// 4 added the board's motion as a source, and shakes as a trigger.
// 5 added swing, solo on tracks and modulators, and bipolar modulators.
constexpr uint8_t kVersion = 5;

void writeName(Writer& w, const char* name) {
  // Zeros after the end, so a name never carries old bytes.
  bool ended = false;
  for (int i = 0; i < kSoundNameLength; ++i) {
    ended = ended || name[i] == '\0';
    w.u8(ended ? 0 : static_cast<uint8_t>(name[i]));
  }
}

void readName(Reader& r, char* out) {
  for (int i = 0; i < kSoundNameLength; ++i) out[i] = static_cast<char>(r.u8());
  out[kSoundNameLength] = '\0';
}

template <int N>
void writeBytes(Writer& w, const uint8_t (&bytes)[N], int count) {
  for (int i = 0; i < count; ++i) w.u8(bytes[i]);
}

// A patch or effects block, whose length is in its first byte.
template <typename T, typename Decode>
bool readBlock(Reader& r, T& out, Decode decode) {
  if (r.n >= r.size) return false;
  const int used = decode(r.data + r.n, r.size - r.n, out);
  if (!used) return false;
  r.n += used;
  return true;
}

void writeAll(const Project& p, Writer& w) {
  for (uint8_t b : kMagic) w.u8(b);
  w.u8(kVersion);
  w.u32(p.bpmHundredths);
  w.u8(p.internalPreset);
  w.u8(p.externalClock ? 1 : 0);
  w.u8(p.fxCustom ? 1 : 0);
  if (p.fxCustom) {
    writeName(w, p.fxName);
    uint8_t fx[synth::kFxBytes];
    writeBytes(w, fx, synth::encodeFx(p.fx, fx, sizeof(fx)));
  }
  w.u8(p.swing);

  w.u8(p.chainLength);
  for (int i = 0; i < p.chainLength; ++i) {
    w.u8(p.chain[i].pattern);
    w.u8(p.chain[i].repeats);
  }
  for (int pat = 0; pat < kPatterns; ++pat) {
    w.u16(p.patternTicks[pat]);
    for (int t = 0; t < kTracks; ++t) w.u8(p.lengths[pat][t]);
  }
  for (const Track& t : p.tracks) {
    w.u8(t.channel);
    w.u8(t.profile);
    w.u8(t.muted ? 1 : 0);
    w.u8(t.stepTicks);
    w.u8(static_cast<uint8_t>(t.arp.mode));
    w.u8(t.arp.rateTicks);
    w.u8(t.arp.octaves);
    w.u8(t.arp.gate);
    const FxConfig& fx = t.fx;
    w.u8(static_cast<uint8_t>(fx.transpose));
    w.u8(static_cast<uint8_t>(fx.chord));
    w.u8(static_cast<uint8_t>(fx.scale));
    w.u8(fx.scaleRoot);
    w.u8(fx.echoRepeats);
    w.u8(fx.echoTicks);
    w.u8(fx.echoDecay);
    w.u8(fx.humanizeTicks);
    w.u8(fx.humanizeVelocity);
    w.u8(static_cast<uint8_t>(fx.curve));
    w.u8(fx.curveAmount);
    for (const CcMod& m : t.mods) {
      w.u8(static_cast<uint8_t>(m.source));
      w.u8(m.cc);
      w.u8(m.low);
      w.u8(m.high);
      w.u8(static_cast<uint8_t>(m.channel));
      w.u8(static_cast<uint8_t>(m.lfo.shape));
      w.u16(m.lfo.periodTicks);
      w.u8(m.lfo.phase);
      w.u8(m.lfo.retrigger ? 1 : 0);
      w.u8(static_cast<uint8_t>(m.env.trigger));
      w.u8(m.env.oneShot ? 1 : 0);
      w.u16(m.env.attackTicks);
      w.u16(m.env.decayTicks);
      w.u8(m.env.sustain);
      w.u16(m.env.releaseTicks);
      w.u8(static_cast<uint8_t>(m.motion.axis));
      w.u8(static_cast<uint8_t>((m.bipolar ? 1 : 0) | (m.solo ? 2 : 0)));
      w.u8(static_cast<uint8_t>(m.depth));
    }
    w.u8(t.synthPreset);
    w.u8(t.synthVoices);
    w.u8(t.synthLevel);
    w.u8(t.synthCustom ? 1 : 0);
    if (t.synthCustom) {
      writeName(w, t.synthName);
      uint8_t patch[synth::kPatchBytes];
      writeBytes(w, patch, synth::encodePatch(t.synthPatch, patch, sizeof(patch)));
      uint8_t mod[synth::kModBytes];
      writeBytes(w, mod, synth::encodeMod(t.synthMod, mod, sizeof(mod)));
    }
    w.u8(t.solo ? 1 : 0);
  }
  w.u16(static_cast<uint16_t>(p.steps.size()));
  for (int i = 0; i < p.steps.size(); ++i) {
    uint8_t pattern, track, index;
    const Step& s = p.steps.at(i, pattern, track, index);
    w.u8(pattern);
    w.u8(track);
    w.u8(index);
    w.u8(s.count);
    for (int n = 0; n < s.count; ++n) w.u8(s.notes[n]);
    w.u8(s.velocity);
    w.u8(s.gate);
    w.u8(s.probability);
    w.u8(s.ratchet);
  }
}

}  // namespace

int encodeProject(const Project& project, uint8_t* out, int capacity) {
  Writer count{nullptr};
  writeAll(project, count);
  if (out && capacity >= count.n) {
    Writer w{out};
    writeAll(project, w);
  }
  return count.n;
}

bool decodeProject(const uint8_t* data, int size, Project* out) {
  Reader r{data, size};
  for (uint8_t b : kMagic) {
    if (r.u8() != b) return false;
  }
  const uint8_t version = r.u8();
  if (version < 1 || version > kVersion) return false;

  // Two passes: check everything, then write. A bad file never touches the project.
  for (int pass = out ? 0 : 1; pass < 2; ++pass) {
    const bool check = pass == 0 || !out;
    Project* p = check ? nullptr : out;
    r.n = 5;
    r.ok = true;

    const uint32_t bpm = r.u32();
    if (bpm < 2000 || bpm > 30000) return false;
    const uint8_t preset = r.u8();
    const bool externalClock = r.u8() != 0;
    bool fxCustom = false;
    char fxName[kSoundNameLength + 1] = "";
    synth::FxSettings fx;
    if (version >= 3) {
      fxCustom = r.u8() != 0;
      if (fxCustom) {
        readName(r, fxName);
        if (!readBlock(r, fx, synth::decodeFx)) return false;
      }
    }
    uint8_t swing = kMinSwing;
    if (version >= 5) {
      swing = r.u8();
      if (swing < kMinSwing || swing > kMaxSwing) return false;
    }
    if (p) {
      p->swing = swing;
      p->bpmHundredths = bpm;
      p->internalPreset = preset;
      p->externalClock = externalClock;
      p->fxCustom = fxCustom;
      std::memcpy(p->fxName, fxName, sizeof(fxName));
      p->fx = fx;
    }

    const uint8_t chainLength = r.u8();
    if (chainLength > kChainLength) return false;
    for (int i = 0; i < kChainLength; ++i) {
      ChainEntry e;
      if (i < chainLength) {
        e.pattern = r.below(kPatterns);
        e.repeats = r.u8();
      }
      if (p) p->chain[i] = e;
    }
    if (p) p->chainLength = chainLength;

    for (int pat = 0; pat < kPatterns; ++pat) {
      const uint16_t ticks = r.u16();
      if (ticks == 0) return false;
      if (p) p->patternTicks[pat] = ticks;
      for (int t = 0; t < kTracks; ++t) {
        const uint8_t length = r.u8();
        if (length < 1 || length > kMaxSteps) return false;
        if (p) p->lengths[pat][t] = length;
      }
    }

    for (int ti = 0; ti < kTracks; ++ti) {
      Track t;
      t.channel = r.below(16);
      t.profile = r.u8();
      t.muted = r.u8() != 0;
      t.stepTicks = r.u8();
      if (t.stepTicks == 0) return false;
      t.arp.mode = static_cast<ArpMode>(r.below(static_cast<uint8_t>(ArpMode::AsPlayed) + 1));
      t.arp.rateTicks = r.u8();
      t.arp.octaves = r.u8();
      t.arp.gate = r.u8();
      FxConfig& fx = t.fx;
      fx.transpose = static_cast<int8_t>(r.u8());
      fx.chord = static_cast<ChordGen>(r.below(static_cast<uint8_t>(ChordGen::kCount)));
      fx.scale = static_cast<Scale>(r.below(static_cast<uint8_t>(Scale::kCount)));
      fx.scaleRoot = r.below(12);
      fx.echoRepeats = r.u8();
      fx.echoTicks = r.u8();
      fx.echoDecay = r.u8();
      fx.humanizeTicks = r.u8();
      fx.humanizeVelocity = r.u8();
      fx.curve = static_cast<VelocityCurve>(
          r.below(static_cast<uint8_t>(VelocityCurve::Compress) + 1));
      fx.curveAmount = r.u8();
      // Version 4 added the board's motion as a source, and shakes as a trigger.
      const ModSource lastSource = version >= 4 ? ModSource::Motion : ModSource::Envelope;
      const EnvTrigger lastTrigger = version >= 4 ? EnvTrigger::Shake : EnvTrigger::Pattern;
      for (CcMod& m : t.mods) {
        m.source = static_cast<ModSource>(r.below(static_cast<uint8_t>(lastSource) + 1));
        m.cc = r.below(128);
        m.low = r.below(128);
        m.high = r.below(128);
        m.channel = static_cast<int8_t>(r.u8());
        if (m.channel < -1 || m.channel > 15) return false;
        m.lfo.shape =
            static_cast<LfoShape>(r.below(static_cast<uint8_t>(LfoShape::SmoothRandom) + 1));
        m.lfo.periodTicks = r.u16();
        if (m.lfo.periodTicks == 0) return false;
        m.lfo.phase = r.u8();
        m.lfo.retrigger = r.u8() != 0;
        m.env.trigger = static_cast<EnvTrigger>(r.below(static_cast<uint8_t>(lastTrigger) + 1));
        m.env.oneShot = r.u8() != 0;
        m.env.attackTicks = r.u16();
        m.env.decayTicks = r.u16();
        m.env.sustain = r.u8();
        m.env.releaseTicks = r.u16();
        if (version >= 4) {
          m.motion.axis = static_cast<MotionAxis>(
              r.below(static_cast<uint8_t>(MotionAxis::Shake) + 1));
        }
        if (version >= 5) {
          const uint8_t flags = r.below(4);
          m.bipolar = (flags & 1) != 0;
          m.solo = (flags & 2) != 0;
          m.depth = static_cast<int8_t>(r.u8());
          if (m.depth < -kMaxDepth) return false;
        }
      }
      if (version >= 2) {
        t.synthPreset = r.u8();
        t.synthVoices = r.u8();
        t.synthLevel = r.u8();
        if (t.synthVoices < 1 || t.synthVoices > kMaxSynthVoices || t.synthLevel > 100) {
          return false;
        }
      } else {
        t.synthPreset = preset;
      }
      if (version >= 3) {
        t.synthCustom = r.u8() != 0;
        if (t.synthCustom) {
          readName(r, t.synthName);
          if (!readBlock(r, t.synthPatch, synth::decodePatch)) return false;
          if (version >= 4 && !readBlock(r, t.synthMod, synth::decodeMod)) return false;
        }
      }
      if (version >= 5) t.solo = r.below(2) != 0;
      if (p) p->tracks[ti] = t;
    }

    const uint16_t count = r.u16();
    if (count > kStepPoolSize) return false;
    if (p) p->steps.clear();
    for (int i = 0; i < count; ++i) {
      const uint8_t pattern = r.below(kPatterns);
      const uint8_t track = r.below(kTracks);
      const uint8_t index = r.below(kMaxSteps);
      Step s;
      s.count = r.u8();
      if (s.count < 1 || s.count > kChordNotes) return false;
      for (int n = 0; n < s.count; ++n) s.notes[n] = r.below(128);
      s.velocity = r.below(128);
      s.gate = r.u8();
      s.probability = r.u8();
      s.ratchet = r.u8();
      if (s.probability > 100 || s.ratchet < 1 || s.gate == 0) return false;
      if (p) {
        Step* slot = p->steps.findOrCreate(pattern, track, index);
        if (!slot) return false;
        *slot = s;
      }
    }
    if (!r.ok || r.n != size) return false;
  }
  return true;
}

}  // namespace seq
