# BAYMUD_TARGET picks the program. "app" is the real firmware; anything else, or unset, is
# the bring-up build. platformio.ini sets it for each environment.
if(BAYMUD_TARGET STREQUAL "app")
  set(srcs "app/app_main.cpp" "app/board_system.cpp" "app/crash_log.cpp" "app/engine.cpp"
           "app/storage.cpp")
else()
  set(srcs "bringup.cpp")
endif()
idf_component_register(SRCS ${srcs}
                       REQUIRES midi synth seq platform ui esp_timer nvs_flash)

if(BAYMUD_TARGET STREQUAL "app")
  # app/crash_log.cpp notes where a crash came from, for the next start to show.
  target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler"
                        "-Wl,--wrap=_esp_error_check_failed" "-Wl,--wrap=__assert_func")
endif()
