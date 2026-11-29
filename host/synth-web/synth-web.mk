# The synth alone as a standalone WebAssembly module, for the web preset editor
# (web/src/presets). No threads and no JavaScript glue, so it runs inside an AudioWorklet
# on any page. Included from host/Makefile after sim/web.mk; needs Emscripten.
#
#   make synth-web      builds host/out/synth-web/synth.wasm
SYNW_OUT := out/synth-web
SYNW_SRC := $(wildcard $(COMP)/synth/src/*.cpp) synth-web/synth_web.cpp
SYNW_FLAGS := -std=c++17 -O3 -g0 -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-parameter \
              -Wdouble-promotion -Werror=double-promotion -I$(COMP)/midi/include -I$(COMP)/synth/include \
              -sSTANDALONE_WASM --no-entry -sINITIAL_MEMORY=4MB -sALLOW_MEMORY_GROWTH=0 \
              -sSTACK_SIZE=256KB -sFILESYSTEM=0

$(SYNW_OUT)/synth.wasm: $(SYNW_SRC) $(LIB_HDR) synth-web/synth-web.mk
	@mkdir -p $(dir $@)
	$(EMXX) $(SYNW_FLAGS) $(SYNW_SRC) -o $@

.PHONY: synth-web
synth-web: $(SYNW_OUT)/synth.wasm
