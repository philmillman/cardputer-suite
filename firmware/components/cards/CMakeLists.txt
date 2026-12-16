idf_component_register(
  SRCS "src/card_writer.cpp" "src/catalog.cpp" "src/eightmu.cpp" "src/eightmu_screens.cpp"
       "src/fingerprints.cpp" "src/io.cpp"
       "src/json_stream.cpp" "src/panel.cpp" "src/readme_text.cpp"
       "src/local_files.cpp" "src/net_model.cpp" "src/net_screens.cpp" "src/picoboot.cpp"
       "src/screens.cpp" "src/scores.cpp" "src/sha256.cpp" "src/splash.cpp" "src/uf2.cpp"
  INCLUDE_DIRS "include"
  REQUIRES ui)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
