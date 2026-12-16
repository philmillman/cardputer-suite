#include "platform/usb_picoboot.h"

#include <atomic>
#include <cstring>
#include <initializer_list>

#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "platform/usb_host_start.h"
#include "usb/usb_host.h"

namespace platform {
namespace {

constexpr const char* kTag = "picoboot";
constexpr uint16_t kVendorId = 0x2E8A;
constexpr uint16_t kProductId = 0x0003;
constexpr uint8_t kVendorClass = 0xFF;
constexpr int kBulkBytes = 4096;
constexpr int kControlDataBytes = 64;
constexpr int kPendingDevices = 8;
// How long a cancelled transfer gets to come back before it's given up on.
constexpr uint32_t kCancelWaitMs = 1000;
// How often the client task looks up from USB events to open or close a device.
constexpr uint32_t kClientTickMs = 50;

usb_host_client_handle_t gClient = nullptr;

// Owned by the client task, and only changed with gLock held.
usb_device_handle_t gDevice = nullptr;
int gInterface = -1;
uint8_t gInEp = 0;
uint8_t gOutEp = 0;
uint16_t gInMps = 0;
uint8_t gMps0 = 0;
usb_transfer_t* gIn = nullptr;
usb_transfer_t* gOut = nullptr;
usb_transfer_t* gControl = nullptr;

// Client task only.
uint8_t gPending[kPendingDevices];
int gPendingCount = 0;
bool gDeviceGone = false;

// Held for the whole of a transfer, and for opening and closing the device, so a device
// is never closed under a transfer.
SemaphoreHandle_t gLock = nullptr;
// Given by the callback of the transfer being waited on.
SemaphoreHandle_t gDone = nullptr;
std::atomic<usb_transfer_t*> gAwaited{nullptr};
// Transfers submitted and not yet back. More than none outside a call means one was
// given up on, and nothing else is sent, or freed, until it comes back.
std::atomic<int> gInFlight{0};
std::atomic<bool> gReady{false};

portMUX_TYPE gStatusLock = portMUX_INITIALIZER_UNLOCKED;
PicobootStatus gStatus;

void countError() {
  portENTER_CRITICAL(&gStatusLock);
  ++gStatus.errors;
  portEXIT_CRITICAL(&gStatusLock);
}

void setReady(bool ready) {
  gReady.store(ready);
  portENTER_CRITICAL(&gStatusLock);
  gStatus.ready = ready;
  portEXIT_CRITICAL(&gStatusLock);
}

void onDone(usb_transfer_t* transfer) {
  gInFlight.fetch_sub(1);
  // One that was given up on mustn't wake whoever is waiting on a later one.
  if (transfer == gAwaited.load()) xSemaphoreGive(gDone);
}

// Submits a transfer and waits for it. The callback runs on the client task, which is
// why the caller can't be that task. On a timeout a bulk endpoint is halted and flushed,
// which brings the transfer back cancelled.
bool run(usb_transfer_t* transfer, bool control, uint32_t timeoutMs) {
  if (gInFlight.load() != 0) return false;
  xSemaphoreTake(gDone, 0);  // a give left over from a transfer that came back late
  gAwaited.store(transfer);
  gInFlight.fetch_add(1);
  const esp_err_t err = control ? usb_host_transfer_submit_control(gClient, transfer)
                                : usb_host_transfer_submit(transfer);
  if (err != ESP_OK) {
    gInFlight.fetch_sub(1);
    ESP_LOGW(kTag, "submit failed: %s", esp_err_to_name(err));
    countError();
    return false;
  }
  if (xSemaphoreTake(gDone, pdMS_TO_TICKS(timeoutMs)) == pdTRUE) {
    if (transfer->status == USB_TRANSFER_STATUS_COMPLETED) return true;
    ESP_LOGW(kTag, "transfer on %02X ended with status %d", transfer->bEndpointAddress,
             static_cast<int>(transfer->status));
    countError();
    return false;
  }
  ESP_LOGW(kTag, "transfer on %02X timed out", transfer->bEndpointAddress);
  countError();
  if (!control) {
    usb_host_endpoint_halt(gDevice, transfer->bEndpointAddress);
    usb_host_endpoint_flush(gDevice, transfer->bEndpointAddress);
  }
  if (xSemaphoreTake(gDone, pdMS_TO_TICKS(kCancelWaitMs)) != pdTRUE) {
    ESP_LOGW(kTag, "the transfer didn't come back cancelled");
  }
  return false;
}

// With gLock held. False when it has to be tried again: an interface can't be released,
// or a transfer freed, while one of its transfers is still out.
bool closeDevice() {
  setReady(false);
  if (gInFlight.load() != 0) return false;
  if (gDevice && gInterface >= 0) {
    const esp_err_t err =
        usb_host_interface_release(gClient, gDevice, static_cast<uint8_t>(gInterface));
    if (err != ESP_OK) {
      ESP_LOGW(kTag, "interface release: %s", esp_err_to_name(err));
      return false;
    }
    gInterface = -1;
  }
  if (gIn) usb_host_transfer_free(gIn);
  if (gOut) usb_host_transfer_free(gOut);
  if (gControl) usb_host_transfer_free(gControl);
  gIn = gOut = gControl = nullptr;
  if (gDevice) {
    const esp_err_t err = usb_host_device_close(gClient, gDevice);
    if (err != ESP_OK) ESP_LOGW(kTag, "device close: %s", esp_err_to_name(err));
  }
  gDevice = nullptr;
  gInterface = -1;
  portENTER_CRITICAL(&gStatusLock);
  gStatus.attached = false;
  gStatus.vid = 0;
  gStatus.pid = 0;
  portEXIT_CRITICAL(&gStatusLock);
  ESP_LOGI(kTag, "device closed");
  return true;
}

// Finds the vendor interface with a bulk endpoint each way. In the boot ROM that's the
// second interface, after the mass storage one.
bool findInterface(const usb_config_desc_t* config, int& interface, int& alternate) {
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(config);
  const int total = config->wTotalLength;
  int current = -1;
  int currentAlternate = 0;
  bool vendor = false;
  uint8_t in = 0;
  uint8_t out = 0;
  uint16_t inMps = 0;
  const auto complete = [&]() { return vendor && in && out; };
  for (int offset = 0; offset + 2 <= total;) {
    const uint8_t length = bytes[offset];
    const uint8_t type = bytes[offset + 1];
    if (length < 2 || offset + length > total) break;
    if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && length >= 9) {
      if (complete()) break;
      current = bytes[offset + 2];
      currentAlternate = bytes[offset + 3];
      vendor = bytes[offset + 5] == kVendorClass;
      in = out = 0;
    } else if (type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && length >= 7 && vendor) {
      const uint8_t endpoint = bytes[offset + 2];
      const bool bulk = (bytes[offset + 3] & 0x03) == 2;
      const uint16_t mps =
          static_cast<uint16_t>((bytes[offset + 4] | (bytes[offset + 5] << 8)) & 0x7FF);
      if (bulk && mps > 0) {
        if ((endpoint & 0x80) && !in) {
          in = endpoint;
          inMps = mps;
        } else if (!(endpoint & 0x80) && !out) {
          out = endpoint;
        }
      }
    }
    offset += length;
  }
  if (!complete()) return false;
  interface = current;
  alternate = currentAlternate;
  gInEp = in;
  gOutEp = out;
  gInMps = inMps;
  return true;
}

// With gLock held.
void openDevice(uint8_t address) {
  if (gDevice) return;  // one device at a time
  if (usb_host_device_open(gClient, address, &gDevice) != ESP_OK) {
    gDevice = nullptr;
    countError();
    return;
  }
  PicobootStatus found;
  found.attached = true;
  const usb_device_desc_t* device = nullptr;
  if (usb_host_get_device_descriptor(gDevice, &device) == ESP_OK && device) {
    found.vid = device->idVendor;
    found.pid = device->idProduct;
    gMps0 = device->bMaxPacketSize0;
  }

  bool ready = false;
  const usb_config_desc_t* config = nullptr;
  int interface = -1;
  int alternate = 0;
  if (found.vid == kVendorId && found.pid == kProductId && gMps0 > 0 &&
      usb_host_get_active_config_descriptor(gDevice, &config) == ESP_OK && config &&
      findInterface(config, interface, alternate) &&
      usb_host_interface_claim(gClient, gDevice, static_cast<uint8_t>(interface),
                               static_cast<uint8_t>(alternate)) == ESP_OK) {
    gInterface = interface;
    ready = usb_host_transfer_alloc(kBulkBytes, 0, &gIn) == ESP_OK &&
            usb_host_transfer_alloc(kBulkBytes, 0, &gOut) == ESP_OK &&
            usb_host_transfer_alloc(USB_SETUP_PACKET_SIZE + kControlDataBytes, 0, &gControl) ==
                ESP_OK;
    if (ready) {
      for (usb_transfer_t* transfer : {gIn, gOut, gControl}) {
        transfer->device_handle = gDevice;
        transfer->callback = onDone;
        transfer->context = nullptr;
      }
      gIn->bEndpointAddress = gInEp;
      gOut->bEndpointAddress = gOutEp;
      gControl->bEndpointAddress = 0;
    }
  }

  portENTER_CRITICAL(&gStatusLock);
  found.errors = gStatus.errors;
  found.ready = ready;
  gStatus = found;
  portEXIT_CRITICAL(&gStatusLock);
  gReady.store(ready);
  ESP_LOGI(kTag, "device %04X:%04X ready=%d interface=%d in=%02X out=%02X", found.vid, found.pid,
           ready, gInterface, gInEp, gOutEp);
  // Anything else stays open, without an interface, so that its leaving is noticed.
}

void onClientEvent(const usb_host_client_event_msg_t* message, void*) {
  if (message->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
    if (gPendingCount < kPendingDevices) gPending[gPendingCount++] = message->new_dev.address;
  } else if (message->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
    if (message->dev_gone.dev_hdl == gDevice) gDeviceGone = true;
  }
}

void clientTask(void*) {
  for (;;) {
    // Transfer callbacks run in here, so it can never wait on gLock: a transfer holding
    // the lock is waiting for exactly this to deliver its callback.
    usb_host_client_handle_events(gClient, pdMS_TO_TICKS(kClientTickMs));
    // Something that isn't a boot ROM is only kept open so that its leaving is noticed.
    // It makes way for whatever arrives next, which may be the Computer, behind a hub.
    if (gDevice && !gDeviceGone && gInterface < 0 && gPendingCount > 0) gDeviceGone = true;
    if (gDeviceGone) {
      gReady.store(false);
      if (xSemaphoreTake(gLock, 0) == pdTRUE) {
        // Tried again next time round when a transfer is still on its way back.
        if (closeDevice()) gDeviceGone = false;
        xSemaphoreGive(gLock);
      }
    }
    if (!gDevice && !gDeviceGone && gPendingCount > 0 && xSemaphoreTake(gLock, 0) == pdTRUE) {
      const uint8_t address = gPending[0];
      --gPendingCount;
      std::memmove(gPending, gPending + 1, static_cast<size_t>(gPendingCount));
      openDevice(address);
      xSemaphoreGive(gLock);
    }
  }
}

// Ends the conversation after a bulk transfer went wrong.
void giveUp() { setReady(false); }

}  // namespace

esp_err_t usbPicobootBegin() {
  gLock = xSemaphoreCreateMutex();
  gDone = xSemaphoreCreateBinary();
  if (!gLock || !gDone) return ESP_ERR_NO_MEM;

  esp_err_t err = usbHostStart();
  if (err != ESP_OK) return err;

  usb_host_client_config_t client = {};
  client.is_synchronous = false;
  client.max_num_event_msg = 5;
  client.async.client_event_callback = onClientEvent;
  client.async.callback_arg = nullptr;
  err = usb_host_client_register(&client, &gClient);
  if (err != ESP_OK) return err;

  // A device already plugged in when the client registers doesn't send NEW_DEV to it.
  int listed = 0;
  uint8_t addresses[kPendingDevices] = {};
  if (usb_host_device_addr_list_fill(kPendingDevices, addresses, &listed) == ESP_OK) {
    for (int i = 0; i < listed && gPendingCount < kPendingDevices; ++i) {
      gPending[gPendingCount++] = addresses[i];
    }
  }

  if (xTaskCreatePinnedToCore(clientTask, "usb_picoboot", 4096, nullptr, 16, nullptr, 0) !=
      pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

PicobootStatus usbPicobootStatus() {
  portENTER_CRITICAL(&gStatusLock);
  const PicobootStatus copy = gStatus;
  portEXIT_CRITICAL(&gStatusLock);
  return copy;
}

bool usbPicobootControl(uint8_t requestType, uint8_t request, uint8_t* data, int length,
                        uint32_t timeoutMs) {
  if (!gLock || length < 0 || length > kControlDataBytes || (length > 0 && !data)) return false;
  xSemaphoreTake(gLock, portMAX_DELAY);
  // Allowed after a bulk transfer went wrong, as long as the device is still there.
  bool ok = gControl != nullptr && gInterface >= 0;
  if (ok) {
    const bool in = (requestType & 0x80) != 0;
    usb_setup_packet_t* setup = reinterpret_cast<usb_setup_packet_t*>(gControl->data_buffer);
    setup->bmRequestType = requestType;
    setup->bRequest = request;
    setup->wValue = 0;
    setup->wIndex = static_cast<uint16_t>(gInterface);
    setup->wLength = static_cast<uint16_t>(length);
    if (!in && length) std::memcpy(gControl->data_buffer + USB_SETUP_PACKET_SIZE, data, length);
    // An IN data stage has to be asked for in whole packets.
    const int stage = in ? (length + gMps0 - 1) / gMps0 * gMps0 : length;
    gControl->num_bytes = USB_SETUP_PACKET_SIZE + stage;
    ok = run(gControl, true, timeoutMs);
    if (ok && in) {
      ok = gControl->actual_num_bytes >= USB_SETUP_PACKET_SIZE + length;
      if (ok) std::memcpy(data, gControl->data_buffer + USB_SETUP_PACKET_SIZE, length);
    }
  }
  xSemaphoreGive(gLock);
  return ok;
}

bool usbPicobootOut(const uint8_t* data, int length, uint32_t timeoutMs) {
  if (!gLock || !data || length <= 0 || length > kBulkBytes) return false;
  xSemaphoreTake(gLock, portMAX_DELAY);
  bool ok = gReady.load() && gOut != nullptr;
  if (ok) {
    std::memcpy(gOut->data_buffer, data, length);
    gOut->num_bytes = length;
    ok = run(gOut, false, timeoutMs) && gOut->actual_num_bytes == length;
    if (!ok) giveUp();
  }
  xSemaphoreGive(gLock);
  return ok;
}

int usbPicobootIn(uint8_t* out, int capacity, uint32_t timeoutMs) {
  if (!gLock || !out || capacity <= 0 || capacity > kBulkBytes) return -1;
  xSemaphoreTake(gLock, portMAX_DELAY);
  int got = -1;
  if (gReady.load() && gIn != nullptr && gInMps > 0) {
    // An IN transfer has to be asked for in whole packets.
    gIn->num_bytes = (capacity + gInMps - 1) / gInMps * gInMps;
    if (gIn->num_bytes <= kBulkBytes && run(gIn, false, timeoutMs)) {
      got = gIn->actual_num_bytes < capacity ? gIn->actual_num_bytes : capacity;
      std::memcpy(out, gIn->data_buffer, got);
    } else {
      giveUp();
    }
  }
  xSemaphoreGive(gLock);
  return got;
}

}  // namespace platform
