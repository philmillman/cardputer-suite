#include "platform/i2c_bus.h"

#include "platform/board.h"

namespace platform {
namespace {

i2c_master_bus_handle_t gBus = nullptr;

}  // namespace

i2c_master_bus_handle_t i2cBus() {
  if (gBus) return gBus;
  i2c_master_bus_config_t config = {};
  config.i2c_port = I2C_NUM_0;
  config.sda_io_num = board::kI2cSda;
  config.scl_io_num = board::kI2cScl;
  config.clk_source = I2C_CLK_SRC_DEFAULT;
  config.glitch_ignore_cnt = 7;
  config.flags.enable_internal_pullup = true;
  ESP_ERROR_CHECK(i2c_new_master_bus(&config, &gBus));
  return gBus;
}

esp_err_t i2cBusRelease() {
  if (!gBus) return ESP_OK;
  const esp_err_t err = i2c_del_master_bus(gBus);
  if (err == ESP_OK) gBus = nullptr;
  return err;
}

}  // namespace platform
