#include "platform/usb_midi_host.h"

#include <atomic>
#include <cstring>

#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi/parser.h"
#include "midi/sysex.h"
#include "platform/usb_host_start.h"
#include "usb/usb_host.h"

namespace platform {
namespace {

constexpr const char* kTag = "usb_host";
constexpr uint8_t kClassAudio = 0x01;
constexpr uint8_t kSubclassMidiStreaming = 0x03;
constexpr int kOutQueue = 256;   // 4-byte USB-MIDI packets
constexpr int kCloseWaits = 50;  // 10ms each, for transfers to come back
constexpr int kPendingDevices = 8;

MidiHandler gHandler = nullptr;
void* gContext = nullptr;
SysexHandler gSysexHandler = nullptr;
void* gSysexContext = nullptr;
midi::SysexAssembler gSysex;
usb_host_client_handle_t gClient = nullptr;

// Owned by the client task. The event callback also runs there.
usb_device_handle_t gDevice = nullptr;
// New devices wait here, so a hub or other device arriving first can't hide the MIDI one.
uint8_t gPending[kPendingDevices];
int gPendingCount = 0;
bool gDeviceGone = false;
int gInterface = -1;
usb_transfer_t* gIn = nullptr;
usb_transfer_t* gOut = nullptr;
bool gInPending = false;

// Shared with senders on other tasks.
std::atomic<bool> gReady{false};
std::atomic<bool> gOutBusy{false};
portMUX_TYPE gOutLock = portMUX_INITIALIZER_UNLOCKED;
uint8_t gOutRing[kOutQueue][4];
int gOutHead = 0;
int gOutTail = 0;

portMUX_TYPE gStatusLock = portMUX_INITIALIZER_UNLOCKED;
UsbHostStatus gStatus;

void countError() {
  portENTER_CRITICAL(&gStatusLock);
  ++gStatus.errors;
  portEXIT_CRITICAL(&gStatusLock);
}

// Sends whatever is queued, as many packets per transfer as fit. Only one transfer is in
// flight at a time, and its completion calls this again.
void kickOut() {
  for (;;) {
    if (!gReady.load() || gOutBusy.exchange(true)) return;
    if (!gReady.load()) {
      gOutBusy.store(false);
      return;
    }
    const int capacity = static_cast<int>(gOut->data_buffer_size / 4);
    int count = 0;
    portENTER_CRITICAL(&gOutLock);
    while (gOutTail != gOutHead && count < capacity) {
      std::memcpy(gOut->data_buffer + count * 4, gOutRing[gOutTail], 4);
      gOutTail = (gOutTail + 1) % kOutQueue;
      ++count;
    }
    portEXIT_CRITICAL(&gOutLock);
    if (count > 0) {
      gOut->num_bytes = count * 4;
      if (usb_host_transfer_submit(gOut) == ESP_OK) return;
      countError();
    }
    gOutBusy.store(false);
    // Something may have been queued after the ring looked empty.
    portENTER_CRITICAL(&gOutLock);
    const bool empty = gOutTail == gOutHead;
    portEXIT_CRITICAL(&gOutLock);
    if (empty) return;
  }
}

// Queues all of `packets` before starting a transfer. A SysEx has to reach the device
// in large enough pieces: the 8mu's receiver ignores a first chunk of three bytes (one
// USB-MIDI packet), so queueing the whole message first makes the first transfer carry
// as many packets as the endpoint holds.
bool queuePackets(const uint8_t* packets, int count) {
  if (!gReady.load() || !gOut || !packets || count <= 0) return false;
  bool queued = false;
  portENTER_CRITICAL(&gOutLock);
  const int used = (gOutHead - gOutTail + kOutQueue) % kOutQueue;
  const int free = kOutQueue - 1 - used;
  if (count <= free) {
    for (int i = 0; i < count; ++i) {
      std::memcpy(gOutRing[gOutHead], packets + i * 4, 4);
      gOutHead = (gOutHead + 1) % kOutQueue;
    }
    queued = true;
  }
  portEXIT_CRITICAL(&gOutLock);
  if (!queued) {
    countError();
    return false;
  }
  kickOut();
  return true;
}

bool queuePacket(const uint8_t packet[4]) { return queuePackets(packet, 1); }

void onOutDone(usb_transfer_t* transfer) {
  if (transfer->status == USB_TRANSFER_STATUS_COMPLETED) {
    portENTER_CRITICAL(&gStatusLock);
    gStatus.packetsOut += static_cast<uint32_t>(transfer->actual_num_bytes / 4);
    portEXIT_CRITICAL(&gStatusLock);
  } else if (transfer->status != USB_TRANSFER_STATUS_NO_DEVICE &&
             transfer->status != USB_TRANSFER_STATUS_CANCELED) {
    countError();
  }
  gOutBusy.store(false);
  kickOut();
}

void onInDone(usb_transfer_t* transfer) {
  gInPending = false;
  if (transfer->status == USB_TRANSFER_STATUS_COMPLETED) {
    uint32_t packets = 0;
    for (int i = 0; i + 4 <= transfer->actual_num_bytes; i += 4) {
      const uint8_t* packet = transfer->data_buffer + i;
      ++packets;
      const midi::SysexFeed feed = gSysex.feed(packet);
      if (feed == midi::SysexFeed::Complete) {
        if (gSysexHandler) gSysexHandler(gSysex.data(), gSysex.length(), gSysexContext);
        continue;
      }
      if (feed == midi::SysexFeed::Partial) continue;
      midi::Event e;
      if (!midi::decodeUsbPacket(packet, e)) continue;
      if (gHandler) gHandler(e, gContext);
    }
    portENTER_CRITICAL(&gStatusLock);
    gStatus.packetsIn += packets;
    portEXIT_CRITICAL(&gStatusLock);
  } else if (transfer->status == USB_TRANSFER_STATUS_NO_DEVICE ||
             transfer->status == USB_TRANSFER_STATUS_CANCELED) {
    return;
  } else {
    countError();
  }
  if (gReady.load() && usb_host_transfer_submit(transfer) == ESP_OK) gInPending = true;
}

void copyProduct(const usb_str_desc_t* desc, char* out, size_t size) {
  out[0] = '\0';
  if (!desc || desc->bLength < 2) return;
  const int chars = (desc->bLength - 2) / 2;
  size_t n = 0;
  for (int i = 0; i < chars && n + 1 < size; ++i) {
    const uint16_t c = desc->wData[i];
    out[n++] = (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '?';
  }
  out[n] = '\0';
}

void closeDevice() {
  gReady.store(false);
  gSysex.reset();
  // Pending transfers come back with NO_DEVICE once the device has gone.
  for (int i = 0; i < kCloseWaits && (gInPending || gOutBusy.load()); ++i) {
    usb_host_client_handle_events(gClient, pdMS_TO_TICKS(10));
  }
  if (gInPending || gOutBusy.load()) ESP_LOGW(kTag, "transfers still pending at close");
  if (gIn && !gInPending) usb_host_transfer_free(gIn);
  if (gOut && !gOutBusy.load()) usb_host_transfer_free(gOut);
  gIn = nullptr;
  gOut = nullptr;
  if (gDevice) {
    if (gInterface >= 0) usb_host_interface_release(gClient, gDevice, static_cast<uint8_t>(gInterface));
    usb_host_device_close(gClient, gDevice);
  }
  gDevice = nullptr;
  gInterface = -1;
  portENTER_CRITICAL(&gOutLock);
  gOutHead = gOutTail = 0;
  portEXIT_CRITICAL(&gOutLock);
  portENTER_CRITICAL(&gStatusLock);
  gStatus.attached = false;
  gStatus.midi = false;
  portEXIT_CRITICAL(&gStatusLock);
  ESP_LOGI(kTag, "device closed");
}

void openDevice(uint8_t address) {
  if (gDevice) return;  // one device at a time
  if (usb_host_device_open(gClient, address, &gDevice) != ESP_OK) {
    gDevice = nullptr;
    countError();
    return;
  }

  UsbHostStatus found;
  found.attached = true;
  const usb_device_desc_t* device = nullptr;
  if (usb_host_get_device_descriptor(gDevice, &device) == ESP_OK && device) {
    found.vid = device->idVendor;
    found.pid = device->idProduct;
  }
  usb_device_info_t info;
  if (usb_host_device_info(gDevice, &info) == ESP_OK) {
    copyProduct(info.str_desc_product, found.product, sizeof(found.product));
  }

  // Walks the raw descriptors for the first MIDI streaming interface and its endpoints.
  const usb_config_desc_t* config = nullptr;
  int chosen = -1;
  int alternate = 0;
  uint8_t inEp = 0;
  uint8_t outEp = 0;
  uint16_t inMps = 0;
  uint16_t outMps = 0;
  if (usb_host_get_active_config_descriptor(gDevice, &config) == ESP_OK && config) {
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(config);
    const int total = config->wTotalLength;
    bool inChosen = false;
    for (int offset = 0; offset + 2 <= total;) {
      const uint8_t length = bytes[offset];
      const uint8_t type = bytes[offset + 1];
      if (length < 2 || offset + length > total) break;
      if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && length >= 9) {
        const uint8_t number = bytes[offset + 2];
        const bool midi = bytes[offset + 5] == kClassAudio && bytes[offset + 6] == kSubclassMidiStreaming;
        if (midi && chosen < 0) {
          chosen = number;
          alternate = bytes[offset + 3];
        }
        inChosen = midi && number == chosen;
      } else if (type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && length >= 7 && inChosen) {
        const uint8_t endpoint = bytes[offset + 2];
        const uint8_t kind = bytes[offset + 3] & 0x03;
        const uint16_t mps = static_cast<uint16_t>((bytes[offset + 4] | (bytes[offset + 5] << 8)) & 0x7FF);
        if ((kind == 2 || kind == 3) && mps > 0) {  // bulk, or interrupt on some devices
          if ((endpoint & 0x80) && !inEp) {
            inEp = endpoint;
            inMps = mps;
          } else if (!(endpoint & 0x80) && !outEp) {
            outEp = endpoint;
            outMps = mps;
          }
        }
      }
      offset += length;
    }
  }

  if (chosen >= 0 && inEp &&
      usb_host_interface_claim(gClient, gDevice, static_cast<uint8_t>(chosen),
                               static_cast<uint8_t>(alternate)) == ESP_OK) {
    gInterface = chosen;
    if (usb_host_transfer_alloc(inMps, 0, &gIn) == ESP_OK) {
      gIn->device_handle = gDevice;
      gIn->bEndpointAddress = inEp;
      gIn->callback = onInDone;
      gIn->context = nullptr;
      gIn->num_bytes = inMps;
    } else {
      gIn = nullptr;
    }
    if (outEp && usb_host_transfer_alloc(outMps, 0, &gOut) == ESP_OK) {
      gOut->device_handle = gDevice;
      gOut->bEndpointAddress = outEp;
      gOut->callback = onOutDone;
      gOut->context = nullptr;
    } else {
      gOut = nullptr;
    }
    found.midi = gIn != nullptr;
  }

  portENTER_CRITICAL(&gStatusLock);
  found.packetsIn = gStatus.packetsIn;
  found.packetsOut = gStatus.packetsOut;
  found.errors = gStatus.errors;
  gStatus = found;
  portEXIT_CRITICAL(&gStatusLock);
  ESP_LOGI(kTag, "device %04X:%04X \"%s\" midi=%d interface=%d in=%02X/%u out=%02X/%u", found.vid,
           found.pid, found.product, found.midi, chosen, inEp, inMps, outEp, outMps);

  if (!found.midi) {
    // Not MIDI, so let it go and try the next device. The status keeps what was seen.
    if (gInterface >= 0) usb_host_interface_release(gClient, gDevice, static_cast<uint8_t>(gInterface));
    usb_host_device_close(gClient, gDevice);
    gDevice = nullptr;
    gInterface = -1;
    return;
  }
  gReady.store(true);
  if (usb_host_transfer_submit(gIn) == ESP_OK) {
    gInPending = true;
  } else {
    countError();
  }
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
    usb_host_client_handle_events(gClient, portMAX_DELAY);
    if (gDeviceGone) {
      gDeviceGone = false;
      closeDevice();
    }
    while (!gDevice && gPendingCount > 0) {
      const uint8_t address = gPending[0];
      --gPendingCount;
      std::memmove(gPending, gPending + 1, static_cast<size_t>(gPendingCount));
      openDevice(address);
    }
  }
}

}  // namespace

void usbMidiHostSetSysexHandler(SysexHandler handler, void* context) {
  gSysexHandler = handler;
  gSysexContext = context;
}

esp_err_t usbMidiHostBegin(MidiHandler handler, void* context) {
  gHandler = handler;
  gContext = context;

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

  if (xTaskCreatePinnedToCore(clientTask, "usb_midi_host", 4096, nullptr, 16, nullptr, 0) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  return ESP_OK;
}

UsbHostStatus usbMidiHostStatus() {
  portENTER_CRITICAL(&gStatusLock);
  const UsbHostStatus copy = gStatus;
  portEXIT_CRITICAL(&gStatusLock);
  return copy;
}

bool usbMidiHostSend(const midi::Event& event) {
  uint8_t packet[4];
  if (!midi::encodeUsbPacket(event, packet)) return false;
  return queuePacket(packet);
}

bool usbMidiHostSendSysex(const uint8_t* data, int length) {
  if (!gReady.load() || !gOut || !data) return false;
  uint8_t packets[midi::kMaxUsbSysexPackets * 4];
  const int count = midi::encodeUsbSysex(data, length, packets, midi::kMaxUsbSysexPackets);
  if (count < 0) return false;
  return queuePackets(packets, count);
}

}  // namespace platform
