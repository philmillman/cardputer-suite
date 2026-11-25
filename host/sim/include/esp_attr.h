#pragma once
#define IRAM_ATTR
#define DRAM_ATTR
#define EXT_RAM_BSS_ATTR
// Survives esp_restart() on the board. The simulator restarts by starting itself again,
// so these start over, as after a power cut.
#define RTC_NOINIT_ATTR
