# BAYMUD_TARGET picks the program. "app" is the Bay Mud firmware, "cards" is Workshop
# Cardputer and "sistra" is Sistra Cardputer; anything else, or unset, is the bring-up
# build. platformio.ini sets it for each environment.
if(BAYMUD_TARGET STREQUAL "app")
  set(srcs "app/app_main.cpp" "app/board_system.cpp" "app/crash_log.cpp" "app/engine.cpp"
           "app/storage.cpp" "app/motion_task.cpp")
elseif(BAYMUD_TARGET STREQUAL "cards")
  set(srcs "cards/cards_main.cpp" "cards/cards_keyboard.cpp" "cards/cards_net.cpp" "cards/cards_store.cpp"
           "cards/cards_system.cpp" "cards/cards_worker.cpp" "cards/eightmu.cpp" "app/crash_log.cpp")
elseif(BAYMUD_TARGET STREQUAL "sistra")
  set(srcs "sistra/sistra_main.cpp" "sistra/sistra_engine.cpp" "sistra/sistra_files.cpp"
           "sistra/sistra_store.cpp" "sistra/sistra_system.cpp" "sistra/sistra_bench.cpp"
           "app/crash_log.cpp" "app/motion_task.cpp")
else()
  set(srcs "bringup.cpp" "app/motion_task.cpp")
endif()
# The same for every target, because the list is read before BAYMUD_TARGET is known. A
# target only links the parts of these it uses.
idf_component_register(SRCS ${srcs}
                       REQUIRES midi motion synth seq platform ui cards sistra esp_timer nvs_flash)

if(BAYMUD_TARGET STREQUAL "app" OR BAYMUD_TARGET STREQUAL "cards" OR
   BAYMUD_TARGET STREQUAL "sistra")
  # app/crash_log.cpp notes where a crash came from, for the next start to show.
  target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler"
                        "-Wl,--wrap=_esp_error_check_failed" "-Wl,--wrap=__assert_func")
endif()
