idf_component_register(
  SRCS "src/adpcm.cpp" "src/capture.cpp" "src/effects.cpp" "src/engine.cpp" "src/import.cpp" "src/pages.cpp"
       "src/player.cpp"
       "src/pool.cpp" "src/project.cpp" "src/project_io.cpp" "src/record_screen.cpp"
       "src/samples_screen.cpp"
       "src/splash.cpp" "src/studio.cpp" "src/system_page.cpp" "src/theme.cpp" "src/voice.cpp"
       "src/wav.cpp"
  INCLUDE_DIRS "include"
  REQUIRES midi synth seq ui
  LDFRAGMENTS "linker.lf")
# The S3's FPU is single precision, so a stray double in the audio path is very slow.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
