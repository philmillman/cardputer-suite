#include <cmath>
#include <cstring>
#include <string>

#include "synth/params.h"
#include "synth/preset_io.h"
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
  for (int i = kPatchParams; i < kParamCount; ++i) {
    const Param p = static_cast<Param>(i);
    const float x = getParam(a.fx, p);
    const float y = getParam(b.fx, p);
    if (exact ? x != y : !near(x, y)) return false;
  }
  return true;
}

}  // namespace

TEST(params_have_unique_keys_and_sane_ranges) {
  for (int i = 0; i < kParamCount; ++i) {
    const ParamInfo& info = paramInfo(i);
    CHECK(info.min < info.max);
    CHECK_EQ(findParam(info.key), i);
    if (info.curve == ParamCurve::Log) CHECK(info.min > 0.0f);
    CHECK((info.scope == ParamScope::Fx) == (i >= kPatchParams));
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
