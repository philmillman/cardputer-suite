idf_component_register(
  SRCS "src/effects.cpp" "src/engine.cpp" "src/key_player.cpp" "src/kits.cpp" "src/looper.cpp"
       "src/pages.cpp" "src/params.cpp" "src/samples.cpp" "src/songs.cpp" "src/splash.cpp"
       "src/theme.cpp" "src/voice.cpp"
  INCLUDE_DIRS "include"
  REQUIRES midi synth seq sistra ui
  LDFRAGMENTS "linker.lf")
# The S3's FPU is single precision, so a stray double in the audio path is very slow.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
