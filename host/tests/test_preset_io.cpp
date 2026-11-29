#include <cmath>
#include <cstring>
#include <string>

#include "synth/params.h"
#include "synth/preset_io.h"
#include "preset_v1.h"
#include "test.h"

using namespace synth;

namespace {

bool near(float a, float b) { return std::fabs(a - b) <= 1e-6f * std::max(1.0f, std::fabs(b)); }

bool samePreset(const Preset& a, const Preset& b, bool exact) {
  if (a.perString != b.perString) return false;
  for (int s = 0; s < kVoices; ++s) {
    // Without per_string only the first patch is written, and the text puts it everywhere.
    const int from = !exact && !b.perString ? 0 : s;
    for (int i = 0; i < kPatchParams; ++i) {
      const Param p = static_cast<Param>(i);
      const float x = getParam(a.patches[s], p);
      const float y = getParam(b.patches[from], p);
      if (exact ? x != y : !near(x, y)) return false;
    }
  }
  for (int i = kPatchParams; i < kFirstModParam; ++i) {
    const Param p = static_cast<Param>(i);
    const float x = getParam(a.fx, p);
    const float y = getParam(b.fx, p);
    if (exact ? x != y : !near(x, y)) return false;
  }
  for (int i = kFirstModParam; i < kParamCount; ++i) {
    const Param p = static_cast<Param>(i);
    const float x = getParam(a.mod, p);
    const float y = getParam(b.mod, p);
    if (exact ? x != y : !near(x, y)) return false;
  }
  return true;
}

// Every modulation setting moved off its default.
Preset modulated(int factory) {
  Preset p = factoryPreset(factory);
  p.mod.lfo[0] = {LfoShape::SampleHold, LfoTrigger::Note, 3.5f};
  p.mod.lfo[1] = {LfoShape::Smooth, LfoTrigger::Shake, 0.05f};
  p.mod.route[0] = {ModSource::TiltX, ModTarget::Cutoff, 0.5f};
  p.mod.route[1] = {ModSource::Lfo1, ModTarget::Pitch, -0.02f};
  p.mod.route[2] = {ModSource::Shake, ModTarget::ReverbMix, 1.0f};
  p.mod.route[3] = {ModSource::Pressure, ModTarget::Level, -0.25f};
  return p;
}

}  // namespace

TEST(params_have_unique_keys_and_sane_ranges) {
  for (int i = 0; i < kParamCount; ++i) {
    const ParamInfo& info = paramInfo(i);
    CHECK(info.min < info.max);
    CHECK_EQ(findParam(info.key), i);
    if (info.curve == ParamCurve::Log) CHECK(info.min > 0.0f);
    const ParamScope scope =
        i < kPatchParams ? ParamScope::Patch
                         : (i < kFirstModParam ? ParamScope::Fx : ParamScope::Mod);
    CHECK(info.scope == scope);
    // A choice covers exactly its named values, and each name reads back.
    if (info.curve == ParamCurve::Choice) {
      const Param p = static_cast<Param>(i);
      CHECK_EQ(choiceCount(p), static_cast<int>(info.max) + 1);
      CHECK(info.min == 0.0f);
      for (int c = 0; c < choiceCount(p); ++c) {
        CHECK_EQ(findChoice(p, choiceKey(p, c)), c);
        CHECK(choiceLabel(p, c)[0] != '\0');
      }
    } else {
      CHECK_EQ(choiceCount(static_cast<Param>(i)), 0);
    }
  }
  CHECK_EQ(findParam("no.such"), -1);
}

TEST(factory_presets_sit_inside_the_param_ranges) {
  for (int n = 0; n < kFactoryPresets; ++n) {
    Preset clamped = factoryPreset(n);
    clampPreset(clamped);
    CHECK(samePreset(clamped, factoryPreset(n), true));
  }
}

TEST(set_param_clamps_and_rounds) {
  Patch patch;
  setParam(patch, Param::Cutoff, 1e9f);
  CHECK(patch.cutoffHz == 14400.0f);
  setParam(patch, Param::Resonance, NAN);
  CHECK(patch.resonance == 0.0f);
  setParam(patch, Param::OscCount, 2.4f);
  CHECK_EQ(patch.oscCount, 2);
  setParam(patch, Param::Engine, 7.0f);
  CHECK(patch.engine == Engine::Mono);
  Preset preset;
  setParam(preset, 3, Param::Detune, 20.0f);
  CHECK(preset.patches[3].detuneCents == 20.0f);
  CHECK(preset.patches[0].detuneCents != 20.0f);
  setParam(preset, 0, Param::DelayFeedback, 2.0f);
  CHECK(preset.fx.delayFeedback == 0.95f);
}

TEST(presets_round_trip_through_binary) {
  for (int n = 0; n < kFactoryPresets; ++n) {
    uint8_t bytes[kPresetBytes];
    CHECK_EQ(encodePreset(factoryPreset(n), bytes, sizeof(bytes)), kPresetBytes);
    Preset back;
    CHECK_EQ(decodePreset(bytes, sizeof(bytes), back), kPresetBytes);
    CHECK(samePreset(back, factoryPreset(n), true));
  }
  uint8_t small[kPresetBytes - 1];
  CHECK_EQ(encodePreset(factoryPreset(0), small, sizeof(small)), 0);
}

TEST(binary_presets_reject_short_or_foreign_data) {
  uint8_t bytes[kPresetBytes];
  encodePreset(factoryPreset(3), bytes, sizeof(bytes));
  Preset back = factoryPreset(9);
  CHECK_EQ(decodePreset(bytes, kPresetBytes - 1, back), 0);
  CHECK(samePreset(back, factoryPreset(9), true));  // untouched
  bytes[0] = 99;
  CHECK_EQ(decodePreset(bytes, sizeof(bytes), back), 0);
}

TEST(modulation_round_trips_through_binary_and_text) {
  const Preset preset = modulated(4);
  uint8_t bytes[kPresetBytes];
  CHECK_EQ(encodePreset(preset, bytes, sizeof(bytes)), kPresetBytes);
  Preset back;
  CHECK_EQ(decodePreset(bytes, sizeof(bytes), back), kPresetBytes);
  CHECK(samePreset(back, preset, true));

  char text[kPresetTextMax];
  const int length = writePresetText(preset, "Tilted", text, sizeof(text));
  CHECK(length > 0);
  CHECK(std::strstr(text, "mod1.source = tilt_x") != nullptr);
  CHECK(std::strstr(text, "lfo1.shape = sample_hold") != nullptr);
  Preset parsed;
  char name[kPresetNameMax + 1];
  CHECK(parsePresetText(text, length, parsed, name, sizeof(name)));
  CHECK(samePreset(parsed, preset, false));
}

TEST(presets_without_modulation_leave_it_out_of_text) {
  char text[kPresetTextMax];
  const int length = writePresetText(factoryPreset(0), "Plain", text, sizeof(text));
  CHECK(length > 0);
  CHECK(std::strstr(text, "lfo1.") == nullptr);
  CHECK(std::strstr(text, "mod1.") == nullptr);
}

TEST(version_1_binary_presets_read_with_no_modulation) {
  // Version 1 had six effect settings and stopped after the patches.
  Preset preset = modulated(2);
  preset.fx.reverbDecay = 0.5f;
  preset.fx.drive = 0.7f;  // not in version 1
  uint8_t bytes[kPresetBytes];
  encodeV1(preset, bytes);
  Preset back;
  CHECK_EQ(decodePreset(bytes, kPresetBytesV1, back), kPresetBytesV1);
  CHECK(!back.mod.active());
  CHECK(sameMod(back.mod, ModSettings{}));
  CHECK(back.patches[0].cutoffHz == preset.patches[0].cutoffHz);
  CHECK(back.fx.reverbDecay == 0.5f);
  CHECK(back.fx.drive == 0.0f);
  CHECK(back.fx.grit == 0.0f);
  // Version 2 needs its modulation block.
  encodePreset(preset, bytes, sizeof(bytes));
  CHECK_EQ(decodePreset(bytes, kPresetBytesV1, back), 0);
}

TEST(text_modulation_skips_unknown_choices) {
  const char* text = "mod1.source = elbow\nmod1.target = cutoff\nmod1.amount = 0.5\n";
  Preset back;
  CHECK(parsePresetText(text, static_cast<int>(std::strlen(text)), back, nullptr, 0));
  CHECK(back.mod.route[0].source == ModSource::Off);
  CHECK(back.mod.route[0].target == ModTarget::Cutoff);
  CHECK(back.mod.route[0].amount == 0.5f);
}

TEST(binary_patches_from_fewer_params_keep_defaults) {
  // A patch written before the last few settings existed.
  uint8_t bytes[kPatchBytes];
  Patch patch = factoryPreset(5).patches[0];
  encodePatch(patch, bytes, sizeof(bytes));
  bytes[0] = kPatchParams - 2;
  Patch back;
  CHECK_EQ(decodePatch(bytes, sizeof(bytes), back), 1 + (kPatchParams - 2) * 4);
  CHECK(back.fmRatio == patch.fmRatio);
  CHECK(back.fmIndexSustain == Patch{}.fmIndexSustain);
}

TEST(presets_round_trip_through_text) {
  for (int n = 0; n < kFactoryPresets; ++n) {
    const Preset& factory = factoryPreset(n);
    char text[kPresetTextMax];
    const int length = writePresetText(factory, factory.name, text, sizeof(text));
    CHECK(length > 0);
    CHECK_EQ(static_cast<int>(std::strlen(text)), length);
    Preset back;
    char name[kPresetNameMax + 1];
    CHECK(parsePresetText(text, length, back, name, sizeof(name)));
    CHECK(std::strcmp(name, factory.name) == 0);
    CHECK(samePreset(back, factory, false));
  }
}

TEST(preset_text_fits_and_reports_overflow) {
  Preset widest = factoryPreset(13);
  for (Patch& p : widest.patches) p.cutoffHz = 12345.678f;
  char text[kPresetTextMax];
  CHECK(writePresetText(widest, "Sixteen chars ok", text, sizeof(text)) > 0);
  char tiny[64];
  CHECK_EQ(writePresetText(widest, "x", tiny, sizeof(tiny)), 0);
  CHECK(tiny[0] == '\0');
}

TEST(preset_text_tolerates_hand_edits) {
  const char* text =
      "# made by hand\n"
      "Name =  My Sound  \n"
      "future_thing = 12\n"
      "cutoff = 800   # darker\n"
      "engine = MONO\n"
      "reverb.mix = 0.5\n"
      "per_string = yes\n"
      "[string 6]\n"
      "engine = fm\n"
      "fm.ratio = 2\n"
      "[strange section]\n"
      "cutoff = 3\n"
      "[string 2]\n"
      "cutoff = 99999\n"
      "gain = not a number\n";
  Preset p;
  char name[17];
  CHECK(parsePresetText(text, static_cast<int>(std::strlen(text)), p, name, sizeof(name)));
  CHECK(std::strcmp(name, "My Sound") == 0);
  CHECK(p.perString);
  CHECK(p.fx.reverbMix == 0.5f);
  CHECK(p.patches[0].engine == Engine::Mono);
  CHECK(p.patches[0].cutoffHz == 800.0f);
  CHECK(p.patches[5].engine == Engine::Fm);
  CHECK(p.patches[5].fmRatio == 2.0f);
  CHECK(p.patches[1].cutoffHz == 14400.0f);
  CHECK(p.patches[1].gain == Patch{}.gain);
  CHECK(p.patches[3].cutoffHz == 800.0f);  // the unknown section's cutoff went nowhere
}

TEST(preset_text_without_settings_is_refused) {
  const char* text = "hello\nname = x\n";
  Preset p = factoryPreset(2);
  char name[17];
  CHECK(!parsePresetText(text, static_cast<int>(std::strlen(text)), p, name, sizeof(name)));
  CHECK(samePreset(p, factoryPreset(2), true));
  CHECK(!parsePresetText("", 0, p, name, sizeof(name)));
}
