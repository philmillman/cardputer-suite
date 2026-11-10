#include "platform/battery.h"

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "platform/board.h"

namespace platform {
namespace {

constexpr const char* kTag = "battery";
constexpr int kSamples = 8;

adc_oneshot_unit_handle_t gUnit = nullptr;
adc_cali_handle_t gCali = nullptr;

}  // namespace

esp_err_t batteryBegin() {
  if (gUnit) return ESP_OK;
  adc_oneshot_unit_init_cfg_t unitConfig = {};
  unitConfig.unit_id = ADC_UNIT_1;
  esp_err_t err = adc_oneshot_new_unit(&unitConfig, &gUnit);
  if (err != ESP_OK) {
    gUnit = nullptr;
    return err;
  }
  adc_oneshot_chan_cfg_t channelConfig = {};
  channelConfig.atten = ADC_ATTEN_DB_12;  // up to about 3.1V, for half of a full cell
  channelConfig.bitwidth = ADC_BITWIDTH_12;
  err = adc_oneshot_config_channel(gUnit, board::kBatteryAdcChannel, &channelConfig);
  if (err != ESP_OK) {
    adc_oneshot_del_unit(gUnit);
    gUnit = nullptr;
    return err;
  }
  adc_cali_curve_fitting_config_t caliConfig = {};
  caliConfig.unit_id = ADC_UNIT_1;
  caliConfig.chan = board::kBatteryAdcChannel;
  caliConfig.atten = ADC_ATTEN_DB_12;
  caliConfig.bitwidth = ADC_BITWIDTH_12;
  if (adc_cali_create_scheme_curve_fitting(&caliConfig, &gCali) != ESP_OK) {
    // Uncalibrated readings are still close enough for a battery gauge.
    ESP_LOGW(kTag, "no ADC calibration, using raw readings");
    gCali = nullptr;
  }
  return ESP_OK;
}

int batteryMillivolts() {
  if (!gUnit) return 0;
  int total = 0;
  int count = 0;
  for (int i = 0; i < kSamples; ++i) {
    int raw = 0;
    if (adc_oneshot_read(gUnit, board::kBatteryAdcChannel, &raw) != ESP_OK) continue;
    int mv = 0;
    if (!gCali || adc_cali_raw_to_voltage(gCali, raw, &mv) != ESP_OK) {
      mv = raw * 3100 / 4095;
    }
    total += mv;
    ++count;
  }
  if (count == 0) return 0;
  return total / count * board::kBatteryDivider;
}

}  // namespace platform
