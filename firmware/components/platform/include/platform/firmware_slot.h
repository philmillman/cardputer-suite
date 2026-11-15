#pragma once
#include "esp_err.h"

namespace platform {

// The board holds two firmwares, one per app slot: Bay Mud in factory and Workshop
// Cardputer in ota_0 (partitions.csv). Each restarts into the other from its own menus.
enum class FirmwareSlot { None, Factory, Ota0 };

// The slot that isn't running, when it holds a firmware image. None when it's empty or
// the partition table has only one slot. Read from flash the first time, then kept.
FirmwareSlot otherFirmwareSlot();

// Makes the other slot the one that boots, after checking its whole image. Restart to go
// there. Fails, changing nothing, when the slot is empty or its image is damaged.
esp_err_t bootOtherFirmwareNext();

}  // namespace platform
