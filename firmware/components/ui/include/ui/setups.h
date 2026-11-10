#pragma once
#include <cstdint>

#include "seq/project.h"
#include "ui/device_map.h"

namespace ui {

class LfoMode;

// Ready-made LFO setups for one device, in /midi/setups/<device>.txt next to its chart in
// /midi/devices/<device>.csv:
//
//   # Lines starting with # are comments.
//   channel = 2                  the channel these slots send on; optional
//
//   setup = Slow filter swell
//   lfo: cc = Cutoff, shape = sine, period = 4 bars, low = 20, high = 100
//   lfo: cc = Mix, shape = triangle, period = 8 bars, low = 40, high = 90, phase = 50
//
//   setup = Swell on each note
//   env: cc = 15, trigger = note, attack = 1/8, decay = 1/4, sustain = 40, release = 1 bar
//
// Each lfo: or env: line fills one slot, up to four per setup. `cc` is a name from the
// chart (any case) or a number. Lengths are written as the Edit page shows them ("1/16",
// "1/8T", "2 bars") and snap to the nearest one it offers. LFO keys: shape (sine,
// triangle, ramp, saw, square, s&h, smooth), period, phase (percent), restart (yes/no).
// Envelope keys: trigger (note, legato, bar), oneshot (yes/no), attack, decay, sustain
// (percent), release. Both take low, high and channel.
constexpr int kMaxSetups = 8;
constexpr int kSetupSlots = 4;
constexpr int kSetupNameLength = 23;

struct Setup {
  char name[kSetupNameLength + 1] = "";
  int count = 0;
  seq::CcMod mods[kSetupSlots];
};

struct SetupFile {
  int8_t channel = -1;  // 0-15, or -1 to keep each slot's channel
  int count = 0;
  Setup setups[kMaxSetups];
};

// CC names are looked up in `device`. A line that can't be read, names a CC the chart
// doesn't have, or aims at an Action sets `errorLine` (from 1) and is skipped. Returns the
// number of setups.
int parseSetups(const char* text, int length, const DeviceMap& device, SetupFile& out,
                int* errorLine = nullptr);

// Puts the setup's slots into `lfo` from `firstSlot` on, stopping at the last slot, all
// showing `profile`. The file's channel wins over each slot's own. Returns the slots
// filled. Takes the LFO lock itself.
int applySetup(const Setup& setup, int8_t channel, LfoMode& lfo, int firstSlot, int profile);

}  // namespace ui
