idf_component_register(
  SRCS "src/splash.cpp" "src/system_page.cpp"
  INCLUDE_DIRS "include"
  REQUIRES ui)
# The S3's FPU is single precision, so a stray double in the audio path is very slow.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
