#include "synth/patch.h"

namespace synth {
namespace {

constexpr Patch pad(float attack, float release, float cutoff, float detune, float sustain = 0.85f) {
  Patch p;
  p.engine = Engine::Pad;
  p.gain = 0.42f;
  p.amp = {attack, 0.6f, sustain, release};
  p.velToAmp = 0.35f;
  p.cutoffHz = cutoff;
  p.resonance = 0.15f;
  p.filterEnv = {attack * 1.5f, 1.2f, 0.5f, release};
  p.filterEnvOctaves = 1.0f;
  p.keyTrack = 0.5f;
  p.vibratoHz = 4.5f;
  p.vibratoCents = 3.0f;
  p.oscCount = 3;
  p.detuneCents = detune;
  return p;
}

constexpr Patch fm(float ratio, float index, float indexDecay, float decay, float sustain, float release) {
  Patch p;
  p.engine = Engine::Fm;
  p.gain = 0.5f;
  p.amp = {0.003f, decay, sustain, release};
  p.velToAmp = 0.7f;
  p.fmRatio = ratio;
  p.fmIndex = index;
  p.fmIndexDecay = indexDecay;
  p.fmIndexSustain = 0.12f;
  return p;
}

constexpr Patch mono(float cutoff, float reso, float envOctaves, float sub, float glide) {
  Patch p;
  p.engine = Engine::Mono;
  p.gain = 0.5f;
  p.amp = {0.004f, 0.4f, 0.75f, 0.12f};
  p.velToAmp = 0.5f;
  p.cutoffHz = cutoff;
  p.resonance = reso;
  p.filterEnv = {0.002f, 0.28f, 0.2f, 0.15f};
  p.filterEnvOctaves = envOctaves;
  p.velToCutoffOctaves = 1.0f;
  p.keyTrack = 0.6f;
  p.vibratoHz = 5.2f;
  p.subLevel = sub;
  p.glideSeconds = glide;
  return p;
}

// These fill the table in place. The whole table is worked out when the firmware is
// compiled, so it sits in flash: built at start-up, it took 11KB of RAM, which Sequencer
// mode couldn't spare once modulation came (it crashed starting up), and building it on
// the fly put 12KB of temporaries on whichever task's stack first asked for a preset.
constexpr void single(Preset& preset, const char* name, const Patch& patch, const FxSettings& fx) {
  preset.name = name;
  for (Patch& p : preset.patches) p = patch;
  preset.fx = fx;
}

constexpr Preset& layered(Preset& preset, const char* name, const FxSettings& fx) {
  preset.name = name;
  preset.perString = true;
  preset.fx = fx;
  return preset;
}

struct Factory {
  Preset presets[kFactoryPresets];

  constexpr Factory() {
    int i = 0;
    const FxSettings wash{0.8f, 0.35f, 0.5f, 0.55f, 0.5f, 0.9f};
    const FxSettings room{0.6f, 0.15f, 0.34f, 0.3f, 0.3f, 0.75f};
    const FxSettings clean{0.0f, 0.0f, 0.3f, 0.2f, 0.15f, 0.6f};
    const FxSettings slap{0.0f, 0.3f, 0.25f, 0.3f, 0.12f, 0.6f};
    const FxSettings tape{0.25f, 0.45f, 0.62f, 0.68f, 0.3f, 0.85f};

    // Pads and strings
    single(presets[i++], "Tidal Strings", pad(0.45f, 1.4f, 1800.0f, 9.0f), wash);
    single(presets[i++], "Slow Whale", pad(1.4f, 2.8f, 900.0f, 12.0f), wash);
    single(presets[i++], "Solina Dust", pad(0.12f, 0.8f, 3200.0f, 6.0f), room);
    single(presets[i++], "Glass Fog", pad(0.8f, 2.0f, 5000.0f, 15.0f, 0.7f), tape);
    single(presets[i++], "Mud Bloom", pad(0.25f, 1.0f, 650.0f, 18.0f), tape);

    // Electric piano and FM
    single(presets[i++], "Tine EP", fm(1.0f, 1.8f, 0.6f, 1.6f, 0.25f, 0.35f), room);
    single(presets[i++], "Bell Tine", fm(3.5f, 2.4f, 0.35f, 2.2f, 0.0f, 0.6f), tape);
    single(presets[i++], "Wurly Bark", fm(1.0f, 4.0f, 0.18f, 0.9f, 0.35f, 0.2f), slap);
    single(presets[i++], "Clean Keys", fm(1.0f, 0.9f, 0.9f, 1.2f, 0.4f, 0.3f), clean);

    // Mono leads and bass
    single(presets[i++], "Round Bass", mono(420.0f, 0.2f, 2.0f, 0.6f, 0.0f), clean);
    single(presets[i++], "Glide Lead", mono(1400.0f, 0.3f, 1.8f, 0.0f, 0.06f), slap);
    single(presets[i++], "Acid Rail", mono(380.0f, 0.75f, 3.8f, 0.0f, 0.03f), slap);
    single(presets[i++], "Fat Unison", mono(900.0f, 0.25f, 1.5f, 0.7f, 0.0f), room);

    // One sound per string, low strings at index 5 in the default string order.
    Preset& dusk = layered(presets[i++], "Six Synths", wash);
    dusk.patches[0] = fm(3.5f, 2.0f, 0.4f, 2.0f, 0.0f, 0.6f);
    dusk.patches[1] = fm(1.0f, 1.6f, 0.6f, 1.6f, 0.25f, 0.4f);
    dusk.patches[2] = pad(0.5f, 1.5f, 2400.0f, 8.0f);
    dusk.patches[3] = pad(0.8f, 2.0f, 1400.0f, 11.0f);
    dusk.patches[4] = pad(0.3f, 1.0f, 800.0f, 14.0f);
    dusk.patches[5] = mono(380.0f, 0.2f, 1.6f, 0.6f, 0.0f);

    Preset& tower = layered(presets[i++], "String Tower", room);
    tower.patches[0] = mono(1800.0f, 0.3f, 1.8f, 0.0f, 0.05f);
    tower.patches[1] = mono(1400.0f, 0.3f, 1.8f, 0.0f, 0.05f);
    tower.patches[2] = fm(2.0f, 1.8f, 0.4f, 1.4f, 0.2f, 0.4f);
    tower.patches[3] = fm(1.0f, 2.2f, 0.4f, 1.4f, 0.3f, 0.4f);
    tower.patches[4] = pad(0.2f, 1.0f, 1100.0f, 10.0f);
    tower.patches[5] = mono(320.0f, 0.3f, 2.2f, 0.7f, 0.0f);

    Preset& orbit = layered(presets[i++], "Orbit Choir", wash);
    orbit.patches[0] = pad(1.2f, 2.5f, 4000.0f, 16.0f, 0.7f);
    orbit.patches[1] = pad(1.0f, 2.5f, 3000.0f, 14.0f, 0.7f);
    orbit.patches[2] = pad(0.8f, 2.2f, 2200.0f, 12.0f);
    orbit.patches[3] = pad(0.6f, 2.0f, 1600.0f, 10.0f);
    orbit.patches[4] = fm(1.0f, 1.2f, 0.8f, 2.0f, 0.4f, 0.8f);
    orbit.patches[5] = fm(0.5f, 1.4f, 0.8f, 2.0f, 0.5f, 0.8f);
  }
};

// constexpr, so a compiler that can't work it out at compile time fails the build
// rather than quietly building it in RAM again.
constexpr Factory kFactory;

}  // namespace

const Preset& factoryPreset(int index) {
  if (index < 0 || index >= kFactoryPresets) index = 0;
  return kFactory.presets[index];
}

}  // namespace synth
