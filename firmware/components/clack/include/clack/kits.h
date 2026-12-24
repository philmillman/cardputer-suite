#pragma once
#include <cstdint>

#include "clack/audio.h"

namespace clack {

// The sounds, in the order host/tools/make_clack_samples.py puts them in the file. Kits name
// them by these; a test checks each against the file's own names.
enum Sound : uint8_t {
  AsusKbdHard, AsusKbdMedium, AsusKbdSoft, AsusKbdSpace, AsusMouse, CameraLatch,
  CarsonMicroflip, ErgoMx, GuitarToggleOff, GuitarToggleOn, HaloHard, HaloShift, HaloSoft,
  HaloSpace, HeatedBlanket, Hi75Hard, Hi75Knob, Hi75Medium, Hi75Soft, Hi75Space, Iidx,
  KvmSwitch, LedBlacklight, LockClosed, LockOpen, LowThumps, MxMaster3, PopperDice,
  PopperEmpty, Ps5Clicky, Ps5Double, Ps5Dull, Ps5Paddle, Ps5Snappy, RaddyHigh, RaddyLow,
  RaddyMedium, Rival3, Rival3Middle, SdClicky, SdDistorted, SdMetallic, SdResonant,
  SdSquelchy, SdStandard, SynthOff, SynthOn, TonalOff, TonalOn, TreadmillFlinty,
  TreadmillPitched, TreadmillSharp, UhkMedium, UhkSoft, UhkSpace,
  kSoundCount,
};

struct KitPad {
  uint8_t sound;
  int8_t semitones;
};

struct Kit {
  const char* name;
  // Whether letting go of a key plays the button's release. A loop can say otherwise.
  bool releases;
  // In kPadKeys' order: high sounds on the top row, middling ones on the middle row and low
  // ones on the bottom row.
  KitPad pads[kPads];
};

constexpr int kKits = 6;
// Out of range gives the first.
const Kit& kit(int index);

}  // namespace clack
