#include "platform/display.h"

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

}  // namespace platform
