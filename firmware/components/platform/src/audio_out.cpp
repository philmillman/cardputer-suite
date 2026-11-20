#include "platform/audio_out.h"

#include "driver/i2c_master.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include "platform/board.h"
#include "platform/i2c_bus.h"

namespace platform {
namespace {

constexpr const char* kTag = "audio";
constexpr int kI2cTimeoutMs = 50;

// M5Unified's start-up for this board: MCLK is derived from BCLK (there's no MCLK
// wire), and at 32 bits per frame MULT_PRE x8 gives the codec's 256fs.
constexpr uint8_t kCodecInit[][2] = {
    {0x00, 0x80},  // reset, CSM on
    {0x01, 0xB5},  // clock manager: MCLK from BCLK
    {0x02, 0x18},  // clock manager: MULT_PRE
    {0x0D, 0x01},  // power up analog
    {0x12, 0x00},  // power up DAC
    {0x13, 0x10},  // enable output to the HP driver
    {0x32, 0xBF},  // DAC volume, 0dB
    {0x37, 0x08},  // bypass DAC equalizer
};

// The ADC as well, for the mic: from M5Unified's _microphone_enabled_cb_cardputer_adv and
// Espressif's es8311.c, written after kCodecInit.
constexpr uint8_t kCodecMicInit[][2] = {
    {0x01, 0xBF},  // clock manager: MCLK from BCLK, ADC and DAC clocks on
    {0x0E, 0x02},  // power up the analog PGA and the ADC modulator
    {0x14, 0x10 | 8},  // MIC1P/MIC1N in, PGA +24dB (3dB steps)
    {0x15, 0x40},  // ADC ramp rate
    {0x16, 0x02},  // ADC digital gain +12dB (6dB steps)
    {0x17, 0xBF},  // ADC volume 0dB
    {0x1B, 0x0A},  // ADC high-pass, against the DC offset
    {0x1C, 0x6A},  // ADC equalizer bypassed, DC offset cancelled
    {0x44, 0x08},  // ADC data to ASDOUT
};

esp_err_t writeRegister(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value) {
  const uint8_t data[2] = {reg, value};
  return i2c_master_transmit(dev, data, sizeof(data), kI2cTimeoutMs);
}

}  // namespace

bool IRAM_ATTR AudioOut::onUnderrun(i2s_chan_handle_t, i2s_event_data_t*, void* self) {
  static_cast<AudioOut*>(self)->underruns_.fetch_add(1, std::memory_order_relaxed);
  return false;
}

esp_err_t AudioOut::begin(bool withMic) {
  i2s_chan_config_t chanConfig = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chanConfig.dma_desc_num = kDmaBlocks;
  chanConfig.dma_frame_num = kBlockFrames;
  chanConfig.auto_clear = true;  // silence rather than repeated audio on an underrun
  // Both directions on one port share its clocks, which the codec runs from.
  esp_err_t err = i2s_new_channel(&chanConfig, &channel_, withMic ? &rx_ : nullptr);
  if (err != ESP_OK) return err;

  i2s_std_config_t stdConfig = {};
  stdConfig.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(kSampleRate);
  stdConfig.slot_cfg =
      I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  stdConfig.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  stdConfig.gpio_cfg.bclk = board::kI2sBclk;
  stdConfig.gpio_cfg.ws = board::kI2sWs;
  stdConfig.gpio_cfg.dout = board::kI2sDout;
  stdConfig.gpio_cfg.din = I2S_GPIO_UNUSED;
  err = i2s_channel_init_std_mode(channel_, &stdConfig);
  if (err != ESP_OK) return err;
  if (rx_) {
    i2s_std_config_t rxConfig = stdConfig;
    rxConfig.gpio_cfg.dout = I2S_GPIO_UNUSED;
    rxConfig.gpio_cfg.din = board::kI2sDin;
    err = i2s_channel_init_std_mode(rx_, &rxConfig);
    if (err != ESP_OK) return err;
  }

  i2s_event_callbacks_t callbacks = {};
  callbacks.on_send_q_ovf = &AudioOut::onUnderrun;
  err = i2s_channel_register_event_callback(channel_, &callbacks, this);
  if (err != ESP_OK) return err;

  // The codec takes its clock from BCLK, so I2S has to be running first.
  err = i2s_channel_enable(channel_);
  if (err != ESP_OK) return err;
  if (rx_) {
    err = i2s_channel_enable(rx_);
    if (err != ESP_OK) return err;
  }

  i2c_device_config_t device = {};
  device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  device.device_address = board::kEs8311Address;
  device.scl_speed_hz = 400000;
  i2c_master_dev_handle_t dev = nullptr;
  err = i2c_master_bus_add_device(i2cBus(), &device, &dev);
  if (err != ESP_OK) return err;
  codec_ = dev;

  for (const auto& entry : kCodecInit) {
    err = writeRegister(dev, entry[0], entry[1]);
    if (err != ESP_OK) {
      ESP_LOGE(kTag, "codec register 0x%02x failed: %s", entry[0], esp_err_to_name(err));
      return err;
    }
  }
  if (rx_) {
    for (const auto& entry : kCodecMicInit) {
      err = writeRegister(dev, entry[0], entry[1]);
      if (err != ESP_OK) {
        ESP_LOGE(kTag, "codec register 0x%02x failed: %s", entry[0], esp_err_to_name(err));
        return err;
      }
    }
  }
  return ESP_OK;
}

bool AudioOut::read(int16_t* mono) {
  if (!rx_) return false;
  int16_t stereo[kBlockFrames * 2];
  size_t got = 0;
  // The write before this one waited for the same clock, so a block is ready or nearly.
  if (i2s_channel_read(rx_, stereo, sizeof(stereo), &got, 2) != ESP_OK && got == 0) return false;
  const int frames = static_cast<int>(got / 4);
  for (int i = 0; i < kBlockFrames; ++i) mono[i] = i < frames ? stereo[i * 2] : 0;
  return frames > 0;
}

esp_err_t AudioOut::setMicGain(uint8_t analogDb, uint8_t digitalDb) {
  if (!codec_) return ESP_ERR_INVALID_STATE;
  const uint8_t pga = static_cast<uint8_t>((analogDb > 30 ? 30 : analogDb) / 3);
  const uint8_t digital = static_cast<uint8_t>((digitalDb > 42 ? 42 : digitalDb) / 6);
  auto dev = static_cast<i2c_master_dev_handle_t>(codec_);
  const esp_err_t err = writeRegister(dev, 0x14, static_cast<uint8_t>(0x10 | pga));
  return err != ESP_OK ? err : writeRegister(dev, 0x16, digital);
}

void AudioOut::write(const int16_t* mono) {
  int16_t stereo[kBlockFrames * 2];
  for (int i = 0; i < kBlockFrames; ++i) {
    stereo[i * 2] = mono[i];
    stereo[i * 2 + 1] = mono[i];
  }
  size_t written = 0;
  i2s_channel_write(channel_, stereo, sizeof(stereo), &written, portMAX_DELAY);
}

esp_err_t AudioOut::setVolumeRegister(uint8_t value) {
  return writeRegister(static_cast<i2c_master_dev_handle_t>(codec_), 0x32, value);
}

}  // namespace platform
