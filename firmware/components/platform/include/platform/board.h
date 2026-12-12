#pragma once
#include "driver/gpio.h"
#include "hal/adc_types.h"

// Cardputer-ADV pins, from M5Stack's schematic and factory firmware.
namespace board {

constexpr gpio_num_t kI2cSda = GPIO_NUM_8;
constexpr gpio_num_t kI2cScl = GPIO_NUM_9;
constexpr uint8_t kEs8311Address = 0x18;
constexpr uint8_t kTca8418Address = 0x34;
constexpr gpio_num_t kKeyboardInt = GPIO_NUM_11;

constexpr gpio_num_t kI2sBclk = GPIO_NUM_41;
constexpr gpio_num_t kI2sWs = GPIO_NUM_43;  // also the default UART0 TX, so no UART console
constexpr gpio_num_t kI2sDout = GPIO_NUM_42;
// The codec's ADC out (ASDOUT), carrying the built-in mic. Schematic page 3, and
// M5Unified's Cardputer-ADV mic set-up.
constexpr gpio_num_t kI2sDin = GPIO_NUM_46;

constexpr gpio_num_t kLcdMosi = GPIO_NUM_35;
constexpr gpio_num_t kLcdSclk = GPIO_NUM_36;
constexpr gpio_num_t kLcdDc = GPIO_NUM_34;
constexpr gpio_num_t kLcdCs = GPIO_NUM_37;
constexpr gpio_num_t kLcdRst = GPIO_NUM_33;
constexpr gpio_num_t kLcdBacklight = GPIO_NUM_38;

constexpr gpio_num_t kSdMiso = GPIO_NUM_39;
constexpr gpio_num_t kSdMosi = GPIO_NUM_14;
constexpr gpio_num_t kSdSclk = GPIO_NUM_40;
constexpr gpio_num_t kSdCs = GPIO_NUM_12;

// Grove, wired for an M5 Unit MIDI as in M5Liven.
constexpr gpio_num_t kGroveTx = GPIO_NUM_2;
constexpr gpio_num_t kGroveRx = GPIO_NUM_1;

// The battery, through a 2:1 divider, as in M5Unified.
constexpr gpio_num_t kBatteryAdc = GPIO_NUM_10;
constexpr adc_channel_t kBatteryAdcChannel = ADC_CHANNEL_9;  // GPIO10 on ADC1
constexpr int kBatteryDivider = 2;

// The original Cardputer (before the ADV) has no I2C bus inside. Its keyboard is a matrix:
// three pins pick one of eight lines through a 74HC138, and seven pins read the keys on
// it, low when pressed. Its other pins above are the same as the ADV's. From M5Stack's
// M5Cardputer library (IOMatrix.h).
constexpr gpio_num_t kMatrixSelect[3] = {GPIO_NUM_8, GPIO_NUM_9, GPIO_NUM_11};
constexpr gpio_num_t kMatrixInputs[7] = {GPIO_NUM_13, GPIO_NUM_15, GPIO_NUM_3, GPIO_NUM_4,
                                         GPIO_NUM_5,  GPIO_NUM_6,  GPIO_NUM_7};

}  // namespace board
