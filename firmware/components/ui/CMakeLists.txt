idf_component_register(
  SRCS "src/app.cpp" "src/canvas.cpp" "src/keys.cpp" "src/screens.cpp" "src/settings.cpp"
       "src/theme.cpp" "src/widgets.cpp"
  INCLUDE_DIRS "include")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wdouble-promotion -Werror=double-promotion -O2)
