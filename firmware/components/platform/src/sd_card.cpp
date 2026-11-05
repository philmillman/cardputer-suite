#include "platform/sd_card.h"

#include <cstdio>
#include <cstring>

#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_vfs_fat.h"
#include "platform/board.h"

namespace platform {
namespace {

sdmmc_card_t* gCard = nullptr;

}  // namespace

esp_err_t sdMount() {
  if (gCard) return ESP_OK;
  // SPI3 belongs to the display.
  spi_bus_config_t bus = {};
  bus.mosi_io_num = board::kSdMosi;
  bus.miso_io_num = board::kSdMiso;
  bus.sclk_io_num = board::kSdSclk;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 4092;
  esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus, SDSPI_DEFAULT_DMA);
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

  sdmmc_host_t host = SDSPI_HOST_DEFAULT();
  host.slot = SPI2_HOST;
  sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
  slot.gpio_cs = board::kSdCs;
  slot.host_id = SPI2_HOST;

  esp_vfs_fat_sdmmc_mount_config_t mount = {};
  mount.format_if_mount_failed = false;  // never wipe someone's card
  mount.max_files = 4;
  mount.allocation_unit_size = 16 * 1024;
  return esp_vfs_fat_sdspi_mount(kSdMountPoint, &host, &slot, &mount, &gCard);
}

bool sdMounted() { return gCard != nullptr; }

bool sdSelfTest(char* message, size_t length) {
  if (!gCard && sdMount() != ESP_OK) {
    std::snprintf(message, length, "SD: no card");
    return false;
  }
  char path[32];
  std::snprintf(path, sizeof(path), "%s/mudtest.txt", kSdMountPoint);
  const char written[] = "cardputer sd test";
  FILE* f = std::fopen(path, "w");
  if (!f) {
    std::snprintf(message, length, "SD: can't write");
    return false;
  }
  std::fputs(written, f);
  std::fclose(f);

  char read[sizeof(written)] = {};
  f = std::fopen(path, "r");
  if (!f) {
    std::snprintf(message, length, "SD: can't read");
    return false;
  }
  std::fgets(read, sizeof(read), f);
  std::fclose(f);
  std::remove(path);

  const bool ok = std::strcmp(read, written) == 0;
  std::snprintf(message, length, ok ? "SD: OK %lluMB" : "SD: read mismatch",
                static_cast<unsigned long long>(gCard->csd.capacity) *
                    gCard->csd.sector_size / (1024 * 1024));
  return ok;
}

}  // namespace platform
