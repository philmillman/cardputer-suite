#include "platform/usb_midi.h"

#include <cstring>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "midi/parser.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "soc/rtc_cntl_struct.h"
#include "tinyusb.h"

#if CONFIG_TINYUSB_CDC_ENABLED
#include "tusb_cdc_acm.h"
#include "tusb_console.h"
#endif

namespace platform {
namespace {

MidiHandler gHandler = nullptr;
void* gContext = nullptr;
SemaphoreHandle_t gSendLock = nullptr;
bool gInstalled = false;

enum StringIndex { kStrLang, kStrMaker, kStrProduct, kStrSerial, kStrMidi, kStrCdc };

// What a computer calls the device and its ports. Bay Mud's unless usbMidiSetNames()
// says otherwise.
const char* kStrings[] = {
    "\x09\x04",
    "DIY",
    "Cardputer Mud",
    "0001",
    "Cardputer Mud MIDI",
    "Cardputer Mud Log",
};

#if CONFIG_TINYUSB_CDC_ENABLED
enum { kItfCdc, kItfCdcData, kItfMidi, kItfMidiStream, kItfCount };
constexpr uint16_t kConfigLength = TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_MIDI_DESC_LEN;
constexpr uint8_t kMidiOut = 0x03;
constexpr uint8_t kMidiIn = 0x83;
#else
enum { kItfMidi, kItfMidiStream, kItfCount };
constexpr uint16_t kConfigLength = TUD_CONFIG_DESC_LEN + TUD_MIDI_DESC_LEN;
constexpr uint8_t kMidiOut = 0x01;
constexpr uint8_t kMidiIn = 0x81;
#endif

// 400mA covers the board with its charger running (roughly 300mA of that).
constexpr uint8_t kConfigDescriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, kItfCount, 0, kConfigLength, 0, 400),
#if CONFIG_TINYUSB_CDC_ENABLED
    TUD_CDC_DESCRIPTOR(kItfCdc, kStrCdc, 0x81, 8, 0x02, 0x82, 64),
#endif
    TUD_MIDI_DESCRIPTOR(kItfMidi, kStrMidi, kMidiOut, kMidiIn, 64),
};

tusb_desc_device_t makeDeviceDescriptor() {
  tusb_desc_device_t d = {};
  d.bLength = sizeof(d);
  d.bDescriptorType = TUSB_DESC_DEVICE;
  d.bcdUSB = 0x0200;
#if CONFIG_TINYUSB_CDC_ENABLED
  d.bDeviceClass = TUSB_CLASS_MISC;
  d.bDeviceSubClass = MISC_SUBCLASS_COMMON;
  d.bDeviceProtocol = MISC_PROTOCOL_IAD;
#endif
  d.bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE;
  // Espressif's shared development VID/PID. A public release should get its own PID.
  d.idVendor = 0x303A;
  d.idProduct = 0x4008;
  d.bcdDevice = 0x0100;
  d.iManufacturer = kStrMaker;
  d.iProduct = kStrProduct;
  d.iSerialNumber = kStrSerial;
  d.bNumConfigurations = 1;
  return d;
}

}  // namespace

void usbMidiSetNames(const char* product, const char* midiPort, const char* logPort) {
  if (product) kStrings[kStrProduct] = product;
  if (midiPort) kStrings[kStrMidi] = midiPort;
  if (logPort) kStrings[kStrCdc] = logPort;
}

esp_err_t usbMidiBegin(MidiHandler handler, void* context) {
  gHandler = handler;
  gContext = context;
  gSendLock = xSemaphoreCreateMutex();

  static const tusb_desc_device_t device = makeDeviceDescriptor();
  tinyusb_config_t config = {};
  config.device_descriptor = &device;
  config.string_descriptor = kStrings;
  config.string_descriptor_count = sizeof(kStrings) / sizeof(kStrings[0]);
  config.external_phy = false;
  config.configuration_descriptor = kConfigDescriptor;
  esp_err_t err = tinyusb_driver_install(&config);
  if (err != ESP_OK) return err;
  gInstalled = true;

#if CONFIG_TINYUSB_CDC_ENABLED
  tinyusb_config_cdcacm_t cdc = {};
  cdc.usb_dev = TINYUSB_USBDEV_0;
  cdc.cdc_port = TINYUSB_CDC_ACM_0;
  err = tusb_cdc_acm_init(&cdc);
  if (err != ESP_OK) return err;
  err = esp_tusb_init_console(TINYUSB_CDC_ACM_0);
#endif
  return err;
}

bool usbMidiMounted() { return gInstalled && tud_mounted(); }

void usbHandBackToSerialJtag() {
  if (gInstalled) {
    tud_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));  // long enough for the host to see the device leave
  }
  // The inverse of what the USB PHY driver does in usb_wrap_ll_phy_enable_external():
  // keep software control, and map the internal PHY back to USB-Serial-JTAG.
  RTCCNTL.usb_conf.sw_hw_usb_phy_sel = 1;
  RTCCNTL.usb_conf.sw_usb_phy_sel = 0;
}

bool usbMidiSend(const midi::Event& event) {
  if (!gInstalled || !tud_midi_mounted()) return false;
  uint8_t packet[4];
  if (!midi::encodeUsbPacket(event, packet)) return false;
  xSemaphoreTake(gSendLock, portMAX_DELAY);
  const bool sent = tud_midi_packet_write(packet);
  xSemaphoreGive(gSendLock);
  return sent;
}

}  // namespace platform

// TinyUSB calls this from its own task when MIDI arrives, which is sooner than
// any polling loop would notice.
extern "C" void tud_midi_rx_cb(uint8_t) {
  uint8_t packet[4];
  while (tud_midi_available()) {
    if (!tud_midi_packet_read(packet)) break;
    midi::Event event;
    if (midi::decodeUsbPacket(packet, event) && platform::gHandler) {
      platform::gHandler(event, platform::gContext);
    }
  }
}
