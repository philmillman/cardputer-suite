#include "platform/ble_midi.h"

#include <atomic>
#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "midi/ble_packet.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

// Not in a public header; NimBLE's own examples declare it the same way.
extern "C" void ble_store_config_init(void);

namespace platform {
namespace {

constexpr const char* kTag = "ble_midi";
constexpr const char* kDeviceName = "Cardputer Mud";
constexpr int kFlushMs = 3;
constexpr int kQueueSize = 128;

// 03B80E5A-EDE8-4B33-A751-6CE34EC4C700, little-endian.
const ble_uuid128_t kServiceUuid =
    BLE_UUID128_INIT(0x00, 0xC7, 0xC4, 0x4E, 0xE3, 0x6C, 0x51, 0xA7, 0x33, 0x4B, 0xE8, 0xED,
                     0x5A, 0x0E, 0xB8, 0x03);
// 7772E5DB-3868-4112-A1A9-F2669D106BF3, little-endian.
const ble_uuid128_t kCharUuid =
    BLE_UUID128_INIT(0xF3, 0x6B, 0x10, 0x9D, 0x66, 0xF2, 0xA9, 0xA1, 0x12, 0x41, 0x68, 0x38,
                     0xDB, 0xE5, 0x72, 0x77);

MidiHandler gHandler = nullptr;
void* gContext = nullptr;
bool gStarted = false;
uint8_t gOwnAddrType = 0;
uint16_t gValueHandle = 0;
std::atomic<uint16_t> gConn{BLE_HS_CONN_HANDLE_NONE};
std::atomic<bool> gSubscribed{false};
std::atomic<uint16_t> gMtu{23};
std::atomic<uint32_t> gPacketsIn{0};
std::atomic<uint32_t> gPacketsOut{0};
std::atomic<uint32_t> gDropped{0};

midi::BleMidiDecoder gDecoder;  // host task only

// Sends come from several tasks, so a spinlock-guarded ring rather than an SPSC queue.
struct Queued {
  midi::Event event;
  uint32_t timeMs;
};
portMUX_TYPE gQueueLock = portMUX_INITIALIZER_UNLOCKED;
Queued gQueue[kQueueSize];
int gHead = 0;
int gCount = 0;

void advertise();

uint32_t nowMs() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void deliver(const midi::Event& e, void*) {
  if (gHandler) gHandler(e, gContext);
}

int midiAccess(uint16_t, uint16_t, ble_gatt_access_ctxt* ctxt, void*) {
  switch (ctxt->op) {
    case BLE_GATT_ACCESS_OP_READ_CHR:
      // The spec has a read return an empty packet.
      return 0;
    case BLE_GATT_ACCESS_OP_WRITE_CHR: {
      uint8_t packet[256];
      uint16_t length = 0;
      if (ble_hs_mbuf_to_flat(ctxt->om, packet, sizeof(packet), &length) != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
      }
      gPacketsIn.fetch_add(1, std::memory_order_relaxed);
      gDecoder.decode(packet, length, deliver, nullptr);
      return 0;
    }
    default:
      return BLE_ATT_ERR_UNLIKELY;
  }
}

const ble_gatt_chr_def kCharacteristics[] = {
    {
        .uuid = &kCharUuid.u,
        .access_cb = midiAccess,
        .arg = nullptr,
        .descriptors = nullptr,
        .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_NOTIFY,
        .min_key_size = 0,
        .val_handle = &gValueHandle,
        .cpfd = nullptr,
    },
    {},
};

const ble_gatt_svc_def kServices[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &kServiceUuid.u,
        .includes = nullptr,
        .characteristics = kCharacteristics,
    },
    {},
};

void disconnected() {
  gConn.store(BLE_HS_CONN_HANDLE_NONE);
  gSubscribed.store(false);
  gMtu.store(23);
  gDecoder.reset();
  taskENTER_CRITICAL(&gQueueLock);
  gCount = 0;
  taskEXIT_CRITICAL(&gQueueLock);
}

int gapEvent(ble_gap_event* event, void*) {
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
      if (event->connect.status != 0) {
        ESP_LOGW(kTag, "connect failed: %d", event->connect.status);
        advertise();
        return 0;
      }
      ESP_LOGI(kTag, "connected, handle %d", event->connect.conn_handle);
      gConn.store(event->connect.conn_handle);
      {
        // 7.5-15ms, for low latency. The central has the final say.
        ble_gap_upd_params params = {};
        params.itvl_min = 6;
        params.itvl_max = 12;
        params.latency = 0;
        params.supervision_timeout = 400;  // 4s
        ble_gap_update_params(event->connect.conn_handle, &params);
      }
      return 0;
    case BLE_GAP_EVENT_DISCONNECT:
      ESP_LOGI(kTag, "disconnected, reason 0x%x", event->disconnect.reason);
      disconnected();
      advertise();
      return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
      if (gConn.load() == BLE_HS_CONN_HANDLE_NONE) advertise();
      return 0;
    case BLE_GAP_EVENT_SUBSCRIBE:
      ESP_LOGI(kTag, "subscribe: handle %d (MIDI is %d), notify %d", event->subscribe.attr_handle,
               gValueHandle, event->subscribe.cur_notify);
      if (event->subscribe.attr_handle == gValueHandle) {
        gSubscribed.store(event->subscribe.cur_notify != 0);
      }
      return 0;
    case BLE_GAP_EVENT_MTU:
      ESP_LOGI(kTag, "MTU %d", event->mtu.value);
      gMtu.store(event->mtu.value);
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
      ESP_LOGI(kTag, "encryption change: %d", event->enc_change.status);
      return 0;
    case BLE_GAP_EVENT_CONN_UPDATE:
      ESP_LOGI(kTag, "connection update: %d", event->conn_update.status);
      return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      // The other end forgot its bond with us: drop ours and pair again.
      ble_gap_conn_desc desc;
      if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
        ble_store_util_delete_peer(&desc.peer_id_addr);
      }
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    default:
      return 0;
  }
}

void advertise() {
  ble_hs_adv_fields fields = {};
  fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  // The MIDI service in the advertisement is how a MIDI app finds us.
  fields.uuids128 = &kServiceUuid;
  fields.num_uuids128 = 1;
  fields.uuids128_is_complete = 1;
  int rc = ble_gap_adv_set_fields(&fields);
  if (rc != 0) {
    ESP_LOGE(kTag, "advertising data: %d", rc);
    return;
  }
  ble_hs_adv_fields response = {};
  response.name = reinterpret_cast<const uint8_t*>(kDeviceName);
  response.name_len = static_cast<uint8_t>(std::strlen(kDeviceName));
  response.name_is_complete = 1;
  rc = ble_gap_adv_rsp_set_fields(&response);
  if (rc != 0) {
    ESP_LOGE(kTag, "scan response: %d", rc);
    return;
  }
  ble_gap_adv_params params = {};
  params.conn_mode = BLE_GAP_CONN_MODE_UND;
  params.disc_mode = BLE_GAP_DISC_MODE_GEN;
  rc = ble_gap_adv_start(gOwnAddrType, nullptr, BLE_HS_FOREVER, &params, gapEvent, nullptr);
  if (rc != 0 && rc != BLE_HS_EALREADY) {
    ESP_LOGE(kTag, "advertising: %d", rc);
  } else {
    ESP_LOGI(kTag, "advertising");
  }
}

void onSync() {
  if (ble_hs_util_ensure_addr(0) != 0 || ble_hs_id_infer_auto(0, &gOwnAddrType) != 0) {
    ESP_LOGE(kTag, "no address");
    return;
  }
  advertise();
}

void onReset(int reason) { ESP_LOGW(kTag, "host reset: %d", reason); }

void hostTask(void*) {
  nimble_port_run();  // returns only after nimble_port_stop()
  nimble_port_freertos_deinit();
}

void notify(const midi::BleMidiEncoder& encoder, uint16_t conn) {
  os_mbuf* om = ble_hs_mbuf_from_flat(encoder.data(), static_cast<uint16_t>(encoder.size()));
  if (!om || ble_gatts_notify_custom(conn, gValueHandle, om) != 0) {
    // notify_custom frees the mbuf itself, even when it fails.
    gDropped.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  gPacketsOut.fetch_add(1, std::memory_order_relaxed);
}

// Packs whatever has queued into as few notifications as fit.
void flushTask(void*) {
  midi::BleMidiEncoder encoder;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(kFlushMs));
    const uint16_t conn = gConn.load();
    if (conn == BLE_HS_CONN_HANDLE_NONE || !gSubscribed.load()) continue;
    encoder.setMaxPacket(gMtu.load() - 3);
    encoder.clear();
    for (;;) {
      Queued q;
      taskENTER_CRITICAL(&gQueueLock);
      const bool have = gCount > 0;
      if (have) {
        q = gQueue[gHead];
        gHead = (gHead + 1) % kQueueSize;
        --gCount;
      }
      taskEXIT_CRITICAL(&gQueueLock);
      if (!have) break;
      if (!encoder.add(q.event, q.timeMs)) {
        notify(encoder, conn);
        encoder.clear();
        encoder.add(q.event, q.timeMs);
      }
    }
    if (!encoder.empty()) notify(encoder, conn);
  }
}

}  // namespace

esp_err_t bleMidiBegin(MidiHandler handler, void* context) {
  if (gStarted) return ESP_OK;
  gHandler = handler;
  gContext = context;
  esp_err_t err = nimble_port_init();
  if (err != ESP_OK) return err;

  ble_hs_cfg.sync_cb = onSync;
  ble_hs_cfg.reset_cb = onReset;
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
  // Just Works pairing, remembered, for centrals that want an encrypted link.
  ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

  ble_svc_gap_init();
  ble_svc_gatt_init();
  int rc = ble_gatts_count_cfg(kServices);
  if (rc == 0) rc = ble_gatts_add_svcs(kServices);
  if (rc == 0) rc = ble_svc_gap_device_name_set(kDeviceName);
  if (rc != 0) {
    ESP_LOGE(kTag, "GATT setup: %d", rc);
    return ESP_FAIL;
  }
  ble_att_set_preferred_mtu(midi::BleMidiEncoder::kCapacity + 3);
  ble_store_config_init();

  nimble_port_freertos_init(hostTask);
  if (xTaskCreatePinnedToCore(flushTask, "ble_midi", 3072, nullptr, 12, nullptr, 0) != pdPASS) {
    return ESP_ERR_NO_MEM;
  }
  gStarted = true;
  return ESP_OK;
}

bool bleMidiSend(const midi::Event& event) {
  if (!gSubscribed.load(std::memory_order_relaxed)) return false;
  const uint32_t time = nowMs();
  bool queued = false;
  taskENTER_CRITICAL(&gQueueLock);
  if (gCount < kQueueSize) {
    gQueue[(gHead + gCount) % kQueueSize] = {event, time};
    ++gCount;
    queued = true;
  }
  taskEXIT_CRITICAL(&gQueueLock);
  if (!queued) gDropped.fetch_add(1, std::memory_order_relaxed);
  return queued;
}

BleMidiStatus bleMidiStatus() {
  BleMidiStatus s;
  s.started = gStarted;
  s.connected = gConn.load() != BLE_HS_CONN_HANDLE_NONE;
  s.subscribed = gSubscribed.load();
  s.mtu = gMtu.load();
  s.packetsIn = gPacketsIn.load(std::memory_order_relaxed);
  s.packetsOut = gPacketsOut.load(std::memory_order_relaxed);
  s.dropped = gDropped.load(std::memory_order_relaxed);
  return s;
}

}  // namespace platform
