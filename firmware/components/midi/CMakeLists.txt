idf_component_register(
  SRCS "src/parser.cpp" "src/ble_packet.cpp"
  INCLUDE_DIRS "include"
  )
# The S3's FPU is single precision, so a stray double in this code is very slow.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
