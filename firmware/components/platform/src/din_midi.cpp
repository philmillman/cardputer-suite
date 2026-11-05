#include "platform/din_midi.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi/parser.h"
#include "platform/board.h"

namespace platform {
namespace {

constexpr uart_port_t kPort = UART_NUM_1;
constexpr int kBaud = 31250;
constexpr int kReceiveBuffer = 512;

MidiHandler gHandler = nullptr;
void* gContext = nullptr;

void receiveTask(void*) {
  midi::StreamParser parser;
  uint8_t bytes[32];
  for (;;) {
    const int count = uart_read_bytes(kPort, bytes, sizeof(bytes), 1);
    for (int i = 0; i < count; ++i) {
      midi::Event event;
      if (parser.feed(bytes[i], event)) gHandler(event, gContext);
    }
  }
}

}  // namespace

esp_err_t dinMidiBegin(MidiHandler handler, void* context) {
  gHandler = handler;
  gContext = context;
  uart_config_t config = {};
  config.baud_rate = kBaud;
  config.data_bits = UART_DATA_8_BITS;
  config.parity = UART_PARITY_DISABLE;
  config.stop_bits = UART_STOP_BITS_1;
  config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  config.source_clk = UART_SCLK_DEFAULT;
  esp_err_t err = uart_driver_install(kPort, kReceiveBuffer, 0, 0, nullptr, 0);
  if (err != ESP_OK) return err;
  if ((err = uart_param_config(kPort, &config)) != ESP_OK) return err;
  if ((err = uart_set_pin(kPort, board::kGroveTx, board::kGroveRx, UART_PIN_NO_CHANGE,
                          UART_PIN_NO_CHANGE)) != ESP_OK) {
    return err;
  }
  // With nothing plugged in, the input would otherwise float and read as noise.
  gpio_pullup_en(board::kGroveRx);
  xTaskCreatePinnedToCore(receiveTask, "din_midi", 2560, nullptr, 12, nullptr, 0);
  return ESP_OK;
}

bool dinMidiSend(const midi::Event& event) {
  uint8_t bytes[3] = {event.status, event.d1, event.d2};
  int length = 3;
  if (event.isRealtime()) {
    length = 1;
  } else if (event.type() == midi::kProgramChange || event.type() == midi::kChannelPressure) {
    length = 2;
  }
  return uart_write_bytes(kPort, bytes, static_cast<size_t>(length)) == length;
}

}  // namespace platform
