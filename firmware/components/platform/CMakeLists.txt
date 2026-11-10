idf_component_register(
  SRCS "src/audio_out.cpp" "src/keyboard.cpp" "src/display.cpp" "src/usb_midi.cpp"
       "src/usb_midi_host.cpp" "src/din_midi.cpp" "src/sd_card.cpp" "src/i2c_bus.cpp"
       "src/battery.cpp" "src/ble_midi.cpp"
  INCLUDE_DIRS "include"
  REQUIRES midi driver esp_driver_i2s esp_driver_i2c esp_driver_gpio esp_driver_uart
           esp_adc fatfs sdmmc esp_driver_sdspi M5GFX esp_tinyusb usb bt esp_timer)
