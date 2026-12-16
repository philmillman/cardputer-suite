idf_component_register(
  SRCS "src/audio_out.cpp" "src/keyboard.cpp" "src/matrix_keyboard.cpp" "src/display.cpp" "src/usb_midi.cpp"
       "src/usb_midi_host.cpp" "src/usb_picoboot.cpp" "src/usb_host_start.cpp" "src/din_midi.cpp"
       "src/sd_card.cpp" "src/i2c_bus.cpp"
       "src/battery.cpp" "src/clock.cpp" "src/imu.cpp" "src/wifi.cpp" "src/http_fetch.cpp" "src/firmware_slot.cpp"
  INCLUDE_DIRS "include"
  REQUIRES midi driver esp_driver_i2s esp_driver_i2c esp_driver_gpio esp_driver_uart
           esp_adc fatfs sdmmc esp_driver_sdspi M5GFX esp_tinyusb usb
  PRIV_REQUIRES app_update esp_partition esp_wifi esp_netif esp_event esp_http_client esp-tls mbedtls nvs_flash)
