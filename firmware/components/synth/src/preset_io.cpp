#include "synth/preset_io.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace synth {
namespace {

constexpr uint8_t kBinaryVersion = 2;

void putFloat(uint8_t* p, float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, 4);
  p[0] = static_cast<uint8_t>(bits);
  p[1] = static_cast<uint8_t>(bits >> 8);
  p[2] = static_cast<uint8_t>(bits >> 16);
  p[3] = static_cast<uint8_t>(bits >> 24);
}

float getFloat(const uint8_t* p) {
  const uint32_t bits = static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
                        static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
  float v;
  std::memcpy(&v, &bits, 4);
  return v;
}

// ---- Text helpers

struct Out {
  char* p;
  int size;
  int length = 0;
  bool full = false;
  void line(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
};

void Out::line(const char* fmt, ...) {
  if (full) return;
  va_list args;
  va_start(args, fmt);
  const int room = size - length;
  const int n = std::vsnprintf(p + length, static_cast<size_t>(room), fmt, args);
  va_end(args);
  if (n < 0 || n >= room) {
    full = true;
    return;
  }
  length += n;
}

void writeValue(Out& out, const char* key, Param p, float value) {
  const ParamInfo& info = paramInfo(p);
  if (info.curve == ParamCurve::Choice) {
    out.line("%s = %s\n", key, choiceKey(p, static_cast<int>(value)));
  } else if (info.curve == ParamCurve::Integer) {
    out.line("%s = %d\n", key, static_cast<int>(value));
  } else {
    out.line("%s = %.6g\n", key, static_cast<double>(value));
  }
}

void writePatch(Out& out, const Patch& patch) {
  for (int i = 0; i < kPatchParams; ++i) {
    const Param p = static_cast<Param>(i);
    writeValue(out, paramInfo(p).key, p, getParam(patch, p));
  }
}

void copyTrimmed(const char* from, const char* to, char* out, int size) {
  while (from < to && std::isspace(static_cast<unsigned char>(*from))) ++from;
  while (to > from && std::isspace(static_cast<unsigned char>(to[-1]))) --to;
  int n = static_cast<int>(to - from);
  if (n > size - 1) n = size - 1;
  std::memcpy(out, from, static_cast<size_t>(n));
  out[n] = '\0';
}

void lower(char* s) {
  for (; *s; ++s) *s = static_cast<char>(std::tolower(static_cast<unsigned char>(*s)));
}

bool parseFloat(const char* text, float& out) {
  if (!text[0]) return false;
  char* end = nullptr;
  const float v = std::strtof(text, &end);
  if (end == text || *end != '\0') return false;
  out = v;
  return true;
}

bool parseBool(const char* text, bool& out) {
  if (!std::strcmp(text, "yes") || !std::strcmp(text, "true") || !std::strcmp(text, "on") ||
      !std::strcmp(text, "1")) {
    out = true;
    return true;
  }
  if (!std::strcmp(text, "no") || !std::strcmp(text, "false") || !std::strcmp(text, "off") ||
      !std::strcmp(text, "0")) {
    out = false;
    return true;
  }
  return false;
}

}  // namespace

// ---- Binary

int encodePatch(const Patch& patch, uint8_t* out, int size) {
  if (size < kPatchBytes) return 0;
  out[0] = kPatchParams;
  for (int i = 0; i < kPatchParams; ++i) {
    putFloat(out + 1 + i * 4, getParam(patch, static_cast<Param>(i)));
  }
  return kPatchBytes;
}

int encodeFx(const FxSettings& fx, uint8_t* out, int size) {
  if (size < kFxBytes) return 0;
  out[0] = kFxParams;
  for (int i = 0; i < kFxParams; ++i) {
    putFloat(out + 1 + i * 4, getParam(fx, static_cast<Param>(kPatchParams + i)));
  }
  return kFxBytes;
}

int encodeMod(const ModSettings& mod, uint8_t* out, int size) {
  if (size < kModBytes) return 0;
  out[0] = kModParams;
  for (int i = 0; i < kModParams; ++i) {
    putFloat(out + 1 + i * 4, getParam(mod, static_cast<Param>(kFirstModParam + i)));
  }
  return kModBytes;
}

int encodePreset(const Preset& preset, uint8_t* out, int size) {
  if (size < kPresetBytes) return 0;
  out[0] = kBinaryVersion;
  out[1] = preset.perString ? 1 : 0;
  int n = 2;
  n += encodeFx(preset.fx, out + n, size - n);
  for (const Patch& patch : preset.patches) n += encodePatch(patch, out + n, size - n);
  n += encodeMod(preset.mod, out + n, size - n);
  return n;
}

int decodePatch(const uint8_t* data, int size, Patch& out) {
  if (size < 1 || data[0] == 0) return 0;
  const int count = data[0];
  const int bytes = 1 + count * 4;
  if (size < bytes) return 0;
  Patch patch;
  for (int i = 0; i < count && i < kPatchParams; ++i) {
    setParam(patch, static_cast<Param>(i), getFloat(data + 1 + i * 4));
  }
  out = patch;
  return bytes;
}

int decodeFx(const uint8_t* data, int size, FxSettings& out) {
  if (size < 1 || data[0] == 0) return 0;
  const int count = data[0];
  const int bytes = 1 + count * 4;
  if (size < bytes) return 0;
  FxSettings fx;
  for (int i = 0; i < count && i < kFxParams; ++i) {
    setParam(fx, static_cast<Param>(kPatchParams + i), getFloat(data + 1 + i * 4));
  }
  out = fx;
  return bytes;
}

int decodeMod(const uint8_t* data, int size, ModSettings& out) {
  if (size < 1 || data[0] == 0) return 0;
  const int count = data[0];
  const int bytes = 1 + count * 4;
  if (size < bytes) return 0;
  ModSettings mod;
  for (int i = 0; i < count && i < kModParams; ++i) {
    setParam(mod, static_cast<Param>(kFirstModParam + i), getFloat(data + 1 + i * 4));
  }
  out = mod;
  return bytes;
}

int decodePreset(const uint8_t* data, int size, Preset& out) {
  if (size < 2 || data[0] == 0 || data[0] > kBinaryVersion) return 0;
  Preset preset;
  preset.name = out.name;
  preset.perString = data[1] != 0;
  int n = 2;
  int used = decodeFx(data + n, size - n, preset.fx);
  if (!used) return 0;
  n += used;
  for (Patch& patch : preset.patches) {
    used = decodePatch(data + n, size - n, patch);
    if (!used) return 0;
    n += used;
  }
  // Version 1 had no modulation, so it keeps the default: nothing routed.
  if (data[0] >= 2) {
    used = decodeMod(data + n, size - n, preset.mod);
    if (!used) return 0;
    n += used;
  }
  out = preset;
  return n;
}

// ---- Text

int writePresetText(const Preset& preset, const char* name, char* out, int size) {
  if (size <= 0) return 0;
  Out o{out, size};
  o.line("# Bay Mud preset\n");
  o.line("format = %d\n", kPresetFormat);
  if (name && name[0]) o.line("name = %s\n", name);
  o.line("per_string = %s\n", preset.perString ? "yes" : "no");
  o.line("\n# Effects, shared by every string\n");
  for (int i = kPatchParams; i < kFirstModParam; ++i) {
    const Param p = static_cast<Param>(i);
    writeValue(o, paramInfo(p).key, p, getParam(preset.fx, p));
  }
  // Only a preset that routes something says how; the rest keep the default.
  if (preset.mod.active()) {
    o.line("\n# Modulation, shared by every string\n");
    for (int i = kFirstModParam; i < kParamCount; ++i) {
      const Param p = static_cast<Param>(i);
      writeValue(o, paramInfo(p).key, p, getParam(preset.mod, p));
    }
  }
  if (preset.perString) {
    for (int s = 0; s < kVoices; ++s) {
      o.line("\n[string %d]%s\n", s + 1,
             s == 0 ? "  # the high string" : (s == kVoices - 1 ? "  # the low string" : ""));
      writePatch(o, preset.patches[s]);
    }
  } else {
    o.line("\n# The sound every string plays\n");
    writePatch(o, preset.patches[0]);
  }
  if (o.full) {
    out[0] = '\0';
    return 0;
  }
  return o.length;
}

bool parsePresetText(const char* text, int length, Preset& out, char* name, int nameSize) {
  if (name && nameSize > 0) name[0] = '\0';
  Preset preset;
  preset.name = out.name;
  // Settings before any [string N] go to every string; a section's go to its string only.
  int section = -1;
  bool any = false;
  const char* end = text + length;
  for (const char* line = text; line < end;) {
    const char* lineEnd = line;
    while (lineEnd < end && *lineEnd != '\n') ++lineEnd;
    const char* next = lineEnd < end ? lineEnd + 1 : end;
    const char* hash = line;
    while (hash < lineEnd && *hash != '#') ++hash;

    char trimmed[48];
    copyTrimmed(line, hash, trimmed, sizeof(trimmed));
    const char* from = line;
    line = next;
    if (!trimmed[0]) continue;

    if (trimmed[0] == '[') {
      lower(trimmed);
      int number = 0;
      section = std::sscanf(trimmed, "[string %d]", &number) == 1 && number >= 1 &&
                        number <= kVoices
                    ? number - 1
                    : -2;  // a section we don't know: skip what's in it
      continue;
    }
    const char* eq = from;
    while (eq < hash && *eq != '=') ++eq;
    if (eq == hash) continue;
    char key[32];
    char value[48];
    copyTrimmed(from, eq, key, sizeof(key));
    copyTrimmed(eq + 1, hash, value, sizeof(value));
    lower(key);
    if (section == -2) continue;

    if (!std::strcmp(key, "name")) {
      // The name keeps its case.
      if (name && nameSize > 0) std::snprintf(name, static_cast<size_t>(nameSize), "%s", value);
      continue;
    }
    if (!std::strcmp(key, "format")) continue;
    lower(value);
    if (!std::strcmp(key, "per_string")) {
      bool on = false;
      if (parseBool(value, on)) {
        preset.perString = on;
        any = true;
      }
      continue;
    }
    const int id = findParam(key);
    if (id < 0) continue;
    const Param p = static_cast<Param>(id);
    float v = 0.0f;
    if (paramInfo(p).curve == ParamCurve::Choice) {
      const int choice = findChoice(p, value);
      if (choice < 0) continue;
      v = static_cast<float>(choice);
    } else if (!parseFloat(value, v)) {
      continue;
    }
    any = true;
    if (paramInfo(p).scope == ParamScope::Fx) {
      setParam(preset.fx, p, v);
    } else if (paramInfo(p).scope == ParamScope::Mod) {
      setParam(preset.mod, p, v);
    } else if (section >= 0) {
      setParam(preset.patches[section], p, v);
    } else {
      for (Patch& patch : preset.patches) setParam(patch, p, v);
    }
  }
  if (!any) return false;
  out = preset;
  return true;
}

}  // namespace synth
