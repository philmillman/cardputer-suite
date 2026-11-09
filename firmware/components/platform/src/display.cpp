#include "platform/display.h"

#include <algorithm>

#include "platform/board.h"

namespace platform {

Display::Display() {
  {
    auto cfg = bus_.config();
    cfg.spi_host = SPI3_HOST;
    cfg.spi_mode = 0;
    cfg.freq_write = 40000000;
    cfg.freq_read = 16000000;
    cfg.spi_3wire = true;
    cfg.use_lock = true;
    cfg.dma_channel = SPI_DMA_CH_AUTO;
    cfg.pin_sclk = board::kLcdSclk;
    cfg.pin_mosi = board::kLcdMosi;
    cfg.pin_miso = -1;
    cfg.pin_dc = board::kLcdDc;
    bus_.config(cfg);
    panel_.setBus(&bus_);
  }
  {
    auto cfg = panel_.config();
    cfg.pin_cs = board::kLcdCs;
    cfg.pin_rst = board::kLcdRst;
    cfg.pin_busy = -1;
    cfg.panel_width = 135;
    cfg.panel_height = 240;
    cfg.memory_width = 240;
    cfg.memory_height = 320;
    cfg.offset_x = 52;
    cfg.offset_y = 40;
    cfg.offset_rotation = 0;
    cfg.readable = false;
    cfg.invert = true;
    cfg.bus_shared = false;
    panel_.config(cfg);
  }
  {
    auto cfg = light_.config();
    cfg.pin_bl = board::kLcdBacklight;
    cfg.pwm_channel = 7;
    cfg.freq = 256;
    cfg.offset = 16;
    light_.config(cfg);
    panel_.setLight(&light_);
  }
  setPanel(&panel_);
  setRotation(1);
}

void Display::pushIndexed(const uint8_t* pixels, const uint16_t* palette) {
  startWrite();
  int buffer = 0;
  for (int y = 0; y < kHeight; y += kStripRows) {
    const int rows = std::min(kStripRows, kHeight - y);
    const int count = rows * kWidth;
    const uint8_t* src = pixels + y * kWidth;

    uint32_t hash = 2166136261u;  // FNV-1a
    for (int i = 0; i < count; ++i) hash = (hash ^ src[i]) * 16777619u;
    const int strip = y / kStripRows;
    if (pushedOnce_ && stripHash_[strip] == hash) continue;
    stripHash_[strip] = hash;

    // The DMA before last used this buffer, and starting the last one waited for it, so
    // it's free to fill while the last one is still going out.
    uint16_t* out = strip_[buffer];
    buffer ^= 1;
    for (int i = 0; i < count; ++i) out[i] = palette[src[i]];
    setAddrWindow(0, y, kWidth, rows);
    writePixelsDMA(out, count, false);
  }
  waitDMA();
  endWrite();
  pushedOnce_ = true;
}

}  // namespace platform
