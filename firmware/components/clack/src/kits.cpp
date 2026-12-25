#include "clack/kits.h"

namespace clack {
namespace {

// Sorted by how the recordings measure (make_clack_samples.py --report): how bright they
// are, how long, and how much of them is low.
constexpr Kit kKitList[kKits] = {
    {"best of", true,
     {{Rival3Middle, 0}, {RaddyHigh, 0}, {MxMaster3, 0}, {AsusMouse, 0}, {LockClosed, 0},
      {LockOpen, 0}, {TonalOn, 0}, {SynthOn, 0}, {PopperDice, 0}, {Iidx, 0},
      {Hi75Space, 0}, {HaloShift, 0}, {UhkSoft, 0}, {CameraLatch, 0}, {PopperEmpty, 0},
      {Ps5Snappy, 0}, {TreadmillPitched, 0}, {LedBlacklight, 0}, {KvmSwitch, 0},
      {LowThumps, -7}, {LowThumps, 0}, {SdResonant, -5}, {Ps5Dull, -5}, {UhkMedium, -7},
      {AsusKbdSoft, -3}, {HaloSpace, -5}}},
    {"thock", true,
     {{Hi75Hard, 0}, {Hi75Space, 0}, {Hi75Knob, 0}, {HaloSoft, 0}, {HaloHard, 0},
      {ErgoMx, 0}, {AsusKbdSpace, 0}, {HeatedBlanket, 0}, {LedBlacklight, 0}, {TreadmillSharp, 0},
      {AsusKbdMedium, 0}, {AsusKbdHard, 0}, {UhkSoft, 0}, {UhkMedium, 0}, {UhkSpace, 0},
      {HaloSpace, 0}, {HaloShift, 0}, {Hi75Soft, 0}, {Hi75Medium, 0},
      {LowThumps, -12}, {LowThumps, -7}, {LowThumps, -3}, {Ps5Dull, -7}, {Ps5Double, -5},
      {AsusKbdSoft, -5}, {UhkMedium, -12}}},
    {"tick", true,
     {{RaddyHigh, 0}, {RaddyHigh, 7}, {AsusMouse, 0}, {AsusMouse, 5}, {Rival3, 0},
      {Rival3Middle, 0}, {MxMaster3, 0}, {MxMaster3, 5}, {KvmSwitch, 0}, {CarsonMicroflip, 7},
      {RaddyLow, 0}, {RaddyMedium, 0}, {SdClicky, 0}, {TreadmillSharp, 0}, {TreadmillPitched, 0},
      {TreadmillFlinty, 0}, {CarsonMicroflip, 0}, {Ps5Clicky, 0}, {SdStandard, 0},
      {TreadmillSharp, -5}, {RaddyLow, -5}, {SdClicky, -7}, {HaloSoft, -5}, {HaloHard, -7},
      {TreadmillPitched, -5}, {RaddyMedium, -7}}},
    {"latch", true,
     {{Iidx, 0}, {LockClosed, 7}, {CameraLatch, 7}, {GuitarToggleOn, 5}, {GuitarToggleOff, 7},
      {LockOpen, 5}, {Ps5Paddle, 5}, {SdDistorted, 0}, {ErgoMx, 0}, {Iidx, 7},
      {CameraLatch, 0}, {LockClosed, 0}, {LockOpen, 0}, {LedBlacklight, 0}, {HeatedBlanket, 0},
      {KvmSwitch, 0}, {GuitarToggleOff, 0}, {GuitarToggleOn, 0}, {Ps5Paddle, 0},
      {CameraLatch, -12}, {LockClosed, -12}, {LockOpen, -12}, {LedBlacklight, -7},
      {HeatedBlanket, -7}, {KvmSwitch, -12}, {GuitarToggleOn, -12}}},
    {"tonal", true,
     {{TonalOn, 3}, {TonalOn, 5}, {TonalOn, 7}, {TonalOn, 10}, {TonalOn, 12},
      {SynthOn, 7}, {SynthOn, 12}, {SynthOff, 7}, {SdMetallic, 7}, {SdMetallic, 12},
      {TonalOn, 0}, {TonalOff, 0}, {SynthOn, 0}, {SynthOff, 0}, {SdResonant, 3},
      {SdMetallic, 0}, {HeatedBlanket, 0}, {SdMetallic, 5}, {SynthOn, 5},
      {SdResonant, -12}, {SdResonant, -7}, {SdResonant, -5}, {SdResonant, 0}, {TonalOff, -12},
      {SdMetallic, -12}, {SynthOff, -12}}},
    {"dice", true,
     {{PopperEmpty, 5}, {PopperDice, 5}, {PopperDice, 12}, {SdSquelchy, 5}, {SdDistorted, 7},
      {TreadmillFlinty, 5}, {Ps5Snappy, 0}, {TreadmillSharp, 5}, {SdSquelchy, 12}, {CameraLatch, 5},
      {PopperEmpty, 0}, {PopperDice, 0}, {SdDistorted, 0}, {Ps5Double, 0}, {SdSquelchy, 0},
      {TreadmillFlinty, 0}, {SdMetallic, 0}, {Iidx, 0}, {LockOpen, 0},
      {PopperEmpty, -12}, {PopperDice, -12}, {PopperEmpty, -5}, {PopperDice, -5},
      {SdDistorted, -12}, {Ps5Double, -7}, {TreadmillFlinty, -7}}},
};

}  // namespace

const Kit& kit(int index) { return kKitList[index >= 0 && index < kKits ? index : 0]; }

}  // namespace clack
