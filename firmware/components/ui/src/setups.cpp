#include "ui/setups.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ui/lfo_mode.h"

namespace ui {
namespace {

constexpr int kWholeNote = seq::kPpqn * 4;

void trimInto(const char* start, const char* end, char* out, size_t size) {
  while (start < end && std::isspace(static_cast<unsigned char>(*start))) ++start;
  while (end > start && std::isspace(static_cast<unsigned char>(end[-1]))) --end;
  size_t n = static_cast<size_t>(end - start);
  if (n >= size) n = size - 1;
  std::memcpy(out, start, n);
  out[n] = '\0';
}

void lower(char* s) {
  for (; *s; ++s) *s = static_cast<char>(std::tolower(static_cast<unsigned char>(*s)));
}

bool number(const char* s, int& out) {
  if (!*s) return false;
  int v = 0;
  for (; *s; ++s) {
    if (*s < '0' || *s > '9') return false;
    v = v * 10 + (*s - '0');
    if (v > 100000) return false;
  }
  out = v;
  return true;
}

bool yesNo(const char* s, bool& out) {
  if (!std::strcmp(s, "yes") || !std::strcmp(s, "on") || !std::strcmp(s, "true")) {
    out = true;
  } else if (!std::strcmp(s, "no") || !std::strcmp(s, "off") || !std::strcmp(s, "false")) {
    out = false;
  } else {
    return false;
  }
  return true;
}

// "1/16", "1/8T", "1 bar", "4 bars" or "0", in ticks.
bool length(const char* s, int& ticks) {
  if (!std::strcmp(s, "0")) {
    ticks = 0;
    return true;
  }
  int n = 0;
  if (s[0] == '1' && s[1] == '/') {
    const char* p = s + 2;
    while (std::isdigit(static_cast<unsigned char>(*p))) n = n * 10 + (*p++ - '0');
    if (n <= 0) return false;
    if (*p == 't') {
      ticks = 2 * kWholeNote / (3 * n);
      ++p;
    } else {
      ticks = kWholeNote / n;
    }
    return *p == '\0' && ticks > 0;
  }
  const char* p = s;
  while (std::isdigit(static_cast<unsigned char>(*p))) n = n * 10 + (*p++ - '0');
  while (*p == ' ') ++p;
  if (n <= 0 || n > 64 || (std::strcmp(p, "bar") != 0 && std::strcmp(p, "bars") != 0)) return false;
  ticks = n * kWholeNote;
  return true;
}

// The value in `table` (via its stepper) nearest to `ticks`.
int snap(int ticks, int (*next)(int, int)) {
  int best = next(-1, 1);  // the smallest
  for (int v = best;;) {
    if (std::abs(v - ticks) < std::abs(best - ticks)) best = v;
    const int after = next(v, 1);
    if (after == v) break;
    v = after;
  }
  return best;
}

bool shape(const char* s, seq::LfoShape& out) {
  struct Name {
    const char* text;
    seq::LfoShape shape;
  };
  static const Name kNames[] = {
      {"sine", seq::LfoShape::Sine},          {"triangle", seq::LfoShape::Triangle},
      {"ramp", seq::LfoShape::Ramp},          {"saw", seq::LfoShape::Saw},
      {"square", seq::LfoShape::Square},      {"s&h", seq::LfoShape::SampleHold},
      {"sample and hold", seq::LfoShape::SampleHold},
      {"smooth", seq::LfoShape::SmoothRandom}, {"smooth random", seq::LfoShape::SmoothRandom},
  };
  for (const Name& n : kNames) {
    if (!std::strcmp(s, n.text)) {
      out = n.shape;
      return true;
    }
  }
  return false;
}

bool trigger(const char* s, seq::EnvTrigger& out) {
  if (!std::strcmp(s, "note") || !std::strcmp(s, "every note")) {
    out = seq::EnvTrigger::Note;
  } else if (!std::strcmp(s, "legato")) {
    out = seq::EnvTrigger::Legato;
  } else if (!std::strcmp(s, "bar") || !std::strcmp(s, "each bar")) {
    out = seq::EnvTrigger::Pattern;
  } else {
    return false;
  }
  return true;
}

// Reads one "lfo:" or "env:" line's "key = value, ..." list into `mod`.
bool readSlot(const char* start, const char* end, bool envelope, const DeviceMap& device,
              seq::CcMod& mod) {
  mod = seq::CcMod{};
  mod.source = envelope ? seq::ModSource::Envelope : seq::ModSource::Lfo;
  mod.lfo.periodTicks = kWholeNote;
  bool haveCc = false;
  bool lowSet = false;
  bool highSet = false;
  for (const char* item = start; item < end;) {
    const char* itemEnd = item;
    while (itemEnd < end && *itemEnd != ',') ++itemEnd;
    const char* eq = item;
    while (eq < itemEnd && *eq != '=') ++eq;
    if (eq == itemEnd) return false;
    char key[16];
    char value[40];
    trimInto(item, eq, key, sizeof(key));
    trimInto(eq + 1, itemEnd, value, sizeof(value));
    item = itemEnd < end ? itemEnd + 1 : end;
    lower(key);
    char valueLower[40];
    std::snprintf(valueLower, sizeof(valueLower), "%s", value);
    lower(valueLower);
    int n = 0;
    int ticks = 0;
    if (!std::strcmp(key, "cc")) {
      const DeviceCc* cc = nullptr;
      if (number(value, n)) {
        if (n > 127) return false;
        cc = device.find(static_cast<uint8_t>(n));
        mod.cc = static_cast<uint8_t>(n);
        // A number the chart doesn't list is allowed, unless it's an Action.
        if (device.blocks(mod.cc)) return false;
      } else {
        cc = device.findByName(value);
        if (!cc || device.blocks(cc->cc)) return false;
        mod.cc = cc->cc;
      }
      if (cc) {
        if (!lowSet) mod.low = cc->min;
        if (!highSet) mod.high = cc->max;
      }
      haveCc = true;
    } else if (!std::strcmp(key, "low") && number(value, n) && n <= 127) {
      mod.low = static_cast<uint8_t>(n);
      lowSet = true;
    } else if (!std::strcmp(key, "high") && number(value, n) && n <= 127) {
      mod.high = static_cast<uint8_t>(n);
      highSet = true;
    } else if (!std::strcmp(key, "channel") && number(value, n) && n >= 1 && n <= 16) {
      mod.channel = static_cast<int8_t>(n - 1);
    } else if (!envelope && !std::strcmp(key, "shape") && shape(valueLower, mod.lfo.shape)) {
    } else if (!envelope && !std::strcmp(key, "period") && length(valueLower, ticks)) {
      mod.lfo.periodTicks = static_cast<uint16_t>(snap(ticks, nextLfoPeriod));
    } else if (!envelope && !std::strcmp(key, "phase") && number(value, n) && n < 100) {
      mod.lfo.phase = static_cast<uint8_t>(n / 5 * 5);
    } else if (!envelope && !std::strcmp(key, "restart") && yesNo(valueLower, mod.lfo.retrigger)) {
    } else if (envelope && !std::strcmp(key, "trigger") && trigger(valueLower, mod.env.trigger)) {
    } else if (envelope && !std::strcmp(key, "oneshot") && yesNo(valueLower, mod.env.oneShot)) {
    } else if (envelope && !std::strcmp(key, "attack") && length(valueLower, ticks)) {
      mod.env.attackTicks = static_cast<uint16_t>(snap(ticks, nextEnvTime));
    } else if (envelope && !std::strcmp(key, "decay") && length(valueLower, ticks)) {
      mod.env.decayTicks = static_cast<uint16_t>(snap(ticks, nextEnvTime));
    } else if (envelope && !std::strcmp(key, "sustain") && number(value, n) && n <= 100) {
      mod.env.sustain = static_cast<uint8_t>(n);
    } else if (envelope && !std::strcmp(key, "release") && length(valueLower, ticks)) {
      mod.env.releaseTicks = static_cast<uint16_t>(snap(ticks, nextEnvTime));
    } else {
      return false;
    }
  }
  return haveCc;
}

}  // namespace

int parseSetups(const char* text, int length, const DeviceMap& device, SetupFile& out,
                int* errorLine) {
  out.channel = -1;
  out.count = 0;
  if (errorLine) *errorLine = 0;
  const char* end = text + length;
  int lineNumber = 0;
  Setup* current = nullptr;
  for (const char* line = text; line < end;) {
    const char* lineEnd = line;
    while (lineEnd < end && *lineEnd != '\n') ++lineEnd;
    ++lineNumber;
    const char* next = lineEnd < end ? lineEnd + 1 : end;
    const char* hash = line;
    while (hash < lineEnd && *hash != '#') ++hash;
    const char* start = line;
    const char* stop = hash;
    while (start < stop && std::isspace(static_cast<unsigned char>(*start))) ++start;
    while (stop > start && std::isspace(static_cast<unsigned char>(stop[-1]))) --stop;
    line = next;
    if (start == stop) continue;
    auto fail = [&]() {
      if (errorLine && *errorLine == 0) *errorLine = lineNumber;
    };

    // "lfo:" and "env:" lines.
    const char* colon = start;
    while (colon < stop && *colon != ':' && *colon != '=') ++colon;
    if (colon < stop && *colon == ':') {
      char kind[8];
      trimInto(start, colon, kind, sizeof(kind));
      lower(kind);
      const bool envelope = !std::strcmp(kind, "env");
      if ((!envelope && std::strcmp(kind, "lfo") != 0) || !current ||
          current->count == kSetupSlots) {
        fail();
        continue;
      }
      seq::CcMod mod;
      if (!readSlot(colon + 1, stop, envelope, device, mod)) {
        fail();
        continue;
      }
      current->mods[current->count++] = mod;
      continue;
    }

    // "key = value" lines.
    if (colon == stop) {
      fail();
      continue;
    }
    char key[16];
    char value[40];
    trimInto(start, colon, key, sizeof(key));
    trimInto(colon + 1, stop, value, sizeof(value));
    lower(key);
    int n = 0;
    if (!std::strcmp(key, "setup")) {
      if (!value[0] || out.count == kMaxSetups) {
        current = nullptr;
        fail();
        continue;
      }
      current = &out.setups[out.count++];
      *current = Setup{};
      std::snprintf(current->name, sizeof(current->name), "%s", value);
    } else if (!std::strcmp(key, "channel")) {
      if (number(value, n) && n >= 1 && n <= 16) {
        out.channel = static_cast<int8_t>(n - 1);
      } else {
        fail();
      }
    }
    // Other keys (like "device") are ignored, so newer files still load.
  }
  // A setup with no slots that loaded is no use.
  int kept = 0;
  for (int i = 0; i < out.count; ++i) {
    if (out.setups[i].count > 0) out.setups[kept++] = out.setups[i];
  }
  out.count = kept;
  return kept;
}

int applySetup(const Setup& setup, int8_t channel, LfoMode& lfo, int firstSlot, int profile) {
  int filled = 0;
  for (int i = 0; i < setup.count && firstSlot + i < kLfoSlots; ++i) {
    const int slot = firstSlot + i;
    {
      LfoMode::Lock lock(lfo);
      seq::CcMod mod = setup.mods[i];
      const int8_t keep = lfo.mod(slot).channel;
      if (mod.channel < 0) mod.channel = channel >= 0 ? channel : (keep < 0 ? 0 : keep);
      lfo.mod(slot) = mod;
    }
    lfo.setProfile(slot, profile, false);
    ++filled;
  }
  lfo.edited();
  return filled;
}

}  // namespace ui
