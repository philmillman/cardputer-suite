#pragma once
// Rebooting into the ROM's download mode just restarts the simulator.
#define RTC_CNTL_OPTION1_REG 0
#define RTC_CNTL_FORCE_DOWNLOAD_BOOT 1
#define REG_WRITE(reg, value) ((void)(reg), (void)(value))
