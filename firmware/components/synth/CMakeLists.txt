idf_component_register(
  SRCS "src/dsp_tables.cpp" "src/effects.cpp" "src/guitar_input.cpp" "src/macros.cpp" "src/params.cpp" "src/preset_io.cpp" "src/presets.cpp" "src/sting.cpp" "src/synth.cpp" "src/voice.cpp" 
  INCLUDE_DIRS "include"
  REQUIRES midi)
# The S3's FPU is single precision, so a stray double in this code is very slow.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
