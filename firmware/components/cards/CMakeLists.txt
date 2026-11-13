idf_component_register(
  SRCS "src/card_writer.cpp" "src/catalog.cpp" "src/io.cpp" "src/json_stream.cpp"
       "src/local_files.cpp" "src/picoboot.cpp" "src/screens.cpp" "src/sha256.cpp" "src/uf2.cpp"
  INCLUDE_DIRS "include"
  REQUIRES ui)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
