idf_component_register(
  SRCS "src/app.cpp" "src/battery.cpp" "src/canvas.cpp" "src/guitar_screens.cpp" "src/guitar_synth.cpp"
       "src/keys.cpp" "src/lfo_mode.cpp" "src/manual_screen.cpp" "src/mod_rows.cpp" "src/lfo_screens.cpp" "src/profiles.cpp" "src/csv.cpp" "src/device_map.cpp" "src/device_store.cpp" "src/setups.cpp"
       "src/screens.cpp" "src/sd_projects.cpp" "src/seq_mode.cpp" "src/seq_screens.cpp" "src/settings.cpp" "src/splash.cpp"
       "src/text_edit.cpp"
       "src/theme.cpp" "src/widgets.cpp"
  INCLUDE_DIRS "include"
  REQUIRES midi synth seq)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
