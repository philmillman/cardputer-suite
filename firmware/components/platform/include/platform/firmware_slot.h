#pragma once
#include "esp_err.h"

namespace platform {

// The board holds two firmwares, one per app slot: Bay Mud in factory and Workshop
// Cardputer in ota_0 (partitions.csv). Each restarts into the other from its own menus.
enum class FirmwareSlot { None, Factory, Ota0 };

// The name each firmware's image carries, from project() in firmware/CMakeLists.txt.
constexpr const char* kBayMudImageName = "bay_mud";
constexpr const char* kWorkshopImageName = "workshop_cardputer";

// The slot that isn't running, when it holds an image named `name`. None when it's empty,
// holds something else (such as a Workshop Cardputer left in factory from before there
// were two slots), or the partition table has only one slot. Read from flash the first
// time, then kept.
FirmwareSlot otherFirmwareSlot(const char* name);

// Makes the other slot the one that boots, after checking its whole image. Restart to go
// there. Fails, changing nothing, when the slot is empty or its image is damaged.
esp_err_t bootOtherFirmwareNext();

}  // namespace platform
