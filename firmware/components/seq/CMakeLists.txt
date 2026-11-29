idf_component_register(
  SRCS "src/project.cpp" "src/project_io.cpp" "src/recorder.cpp" "src/sequencer.cpp"
       "src/tap_tempo.cpp"
  INCLUDE_DIRS "include"
  REQUIRES midi synth)
# The S3's FPU is single precision, so a stray double in this code is very slow.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
