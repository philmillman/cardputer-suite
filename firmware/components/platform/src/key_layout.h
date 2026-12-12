#pragma once
#include "platform/keyboard.h"

namespace platform {

// What's printed on each key of the 4 x 14 grid, the same on both Cardputers.
constexpr char kKeyLayout[4][14] = {
    {'`', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', kKeyDelete},
    {kKeyTab, 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\\'},
    {kKeyFn, kKeyShift, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', kKeyEnter},
    {kKeyCtrl, kKeyOpt, kKeyAlt, 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', ' '},
};

}  // namespace platform
