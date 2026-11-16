#include "platform/firmware_slot.h"

#include <cstring>

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"

namespace platform {
namespace {

constexpr const char* kTag = "slot";

const esp_partition_t* findApp(esp_partition_subtype_t subtype) {
  return esp_partition_find_first(ESP_PARTITION_TYPE_APP, subtype, nullptr);
}

// The app partition that isn't running, or null when there's only the one.
const esp_partition_t* otherPartition() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* factory = findApp(ESP_PARTITION_SUBTYPE_APP_FACTORY);
  const esp_partition_t* ota0 = findApp(ESP_PARTITION_SUBTYPE_APP_OTA_0);
  if (!running || !factory || !ota0) return nullptr;
  return running->address == factory->address ? ota0 : factory;
}

}  // namespace

FirmwareSlot otherFirmwareSlot(const char* name) {
  static bool read = false;
  static FirmwareSlot slot = FirmwareSlot::None;
  if (read) return slot;
  read = true;
  const esp_partition_t* other = otherPartition();
  if (!other) return slot;
  // Only the image's description, which an erased slot doesn't have. Checking the whole
  // image takes a moment, so that waits until someone asks to go there.
  esp_app_desc_t desc;
  if (esp_ota_get_partition_description(other, &desc) != ESP_OK) return slot;
  ESP_LOGI(kTag, "%s holds %s %s", other->label, desc.project_name, desc.version);
  if (std::strncmp(desc.project_name, name, sizeof(desc.project_name)) != 0) return slot;
  slot = other->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY ? FirmwareSlot::Factory
                                                             : FirmwareSlot::Ota0;
  return slot;
}

esp_err_t bootOtherFirmwareNext() {
  const esp_partition_t* other = otherPartition();
  if (!other) return ESP_ERR_NOT_FOUND;
  // Checks the image first. For factory it then blanks otadata, which is how the
  // bootloader is told to start factory.
  const esp_err_t err = esp_ota_set_boot_partition(other);
  if (err != ESP_OK) ESP_LOGE(kTag, "can't boot %s: %s", other->label, esp_err_to_name(err));
  return err;
}

}  // namespace platform
