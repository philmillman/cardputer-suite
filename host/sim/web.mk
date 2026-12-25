# The simulator in a browser: Bay Mud, Sistra Cardputer and Clackputer built with Emscripten,
# with the page in sim/web. Included from host/Makefile after sim/sim.mk; needs Emscripten
# (brew install emscripten).
#
#   make sim-web        builds host/out/sim-web
#   make sim-web-serve  builds it and serves it at http://localhost:8765
EMXX ?= em++
SIMW_BUILD := $(BUILD)/sim-web
SIMW_OUT := out/sim-web

SIMW_CXXFLAGS := -std=c++17 -O2 -g0 -pthread -fwasm-exceptions -Wall -Wextra -Wno-unused-parameter \
                 -MMD -MP -I$(SIM)/include $(INCLUDES) -Itools -I$(COMP)/platform/include -I$(FW)/main
# Threads are tasks, so a pool for every task the firmwares start. Memory is fixed, since
# growing it is slow with threads: enough for Sistra's 6.7MB pool and the SD card's files.
SIMW_LDFLAGS := -pthread -fwasm-exceptions -sPTHREAD_POOL_SIZE=8 -sINITIAL_MEMORY=192MB \
                -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=1MB -sENVIRONMENT=web,worker \
                -lidbfs.js -sEXPORTED_RUNTIME_METHODS=FS,IDBFS,HEAPU8,HEAPU32
# What a new SD card has on it, as make sim-sd puts on the desktop's.
SIMW_SEED := --preload-file $(ROOT)/midi@/seed/midi --preload-file $(ROOT)/profiles@/seed/profiles \
             $(foreach d,$(filter-out %.md,$(wildcard $(ROOT)/demos/*)),--preload-file $(d)@/seed/$(notdir $(d)))

SIMW_WEB_SRC := $(filter-out $(SIM)/src/web/main.cpp,$(wildcard $(SIM)/src/web/*.cpp))
SIMW_DRIVER_OBJ := $(patsubst $(SIM)/src/%.cpp,$(SIMW_BUILD)/sim/%.o,$(SIM_CORE_SRC) $(SIMW_WEB_SRC))
simw_fw_obj = $(patsubst $(ROOT)/%.cpp,$(SIMW_BUILD)/fw/%.o,$(1))
SIMW_LIB_OBJ := $(call simw_fw_obj,$(LIB_SRC))

$(SIMW_BUILD)/fw/%.o: $(ROOT)/%.cpp
	@mkdir -p $(dir $@)
	$(EMXX) $(SIMW_CXXFLAGS) -include $(SIM)/include/sim/fs.h -c $< -o $@

$(SIMW_BUILD)/clack_samples.o: $(FW)/main/clack/clack_samples.S $(SIM_CLACK_SAMPLES)
	@mkdir -p $(dir $@)
	$(EMXX) -pthread -DCLACK_SAMPLES_FILE='"$(abspath $(SIM_CLACK_SAMPLES))"' -c $< -o $@

$(SIMW_BUILD)/sim/%.o: $(SIM)/src/%.cpp
	@mkdir -p $(dir $@)
	$(EMXX) $(SIMW_CXXFLAGS) -c $< -o $@

$(SIMW_BUILD)/main_%.o: $(SIM)/src/web/main.cpp
	@mkdir -p $(dir $@)
	$(EMXX) $(SIMW_CXXFLAGS) -DSIM_FIRMWARE='"$*"' -DSIM_BOARD='"$(SIM_BOARD_$*)"' -c $< -o $@

$(SIMW_OUT)/sim_%.js: $(SIMW_BUILD)/main_%.o $(SIMW_DRIVER_OBJ) $(SIMW_LIB_OBJ)
	@mkdir -p $(dir $@)
	$(EMXX) $(filter %.o,$^) $(SIMW_LDFLAGS) $(SIMW_SEED) \
	  --preload-file $(SIM_PARTITIONS_$*)@/partitions.csv -o $@

$(SIMW_OUT)/sim_baymud.js: $(call simw_fw_obj,$(SIM_BAYMUD_SRC))
$(SIMW_OUT)/sim_sistra.js: $(call simw_fw_obj,$(SIM_SISTRA_SRC))
$(SIMW_OUT)/sim_clack.js: $(call simw_fw_obj,$(SIM_CLACK_SRC)) $(SIMW_BUILD)/clack_samples.o
# It has no use for an SD card.
$(SIMW_OUT)/sim_clack.js: SIMW_SEED :=

$(SIMW_OUT)/%: $(SIM)/web/%
	@mkdir -p $(dir $@)
	cp $< $@

.PHONY: sim-web sim-web-serve
sim-web: $(SIMW_OUT)/sim_baymud.js $(SIMW_OUT)/sim_sistra.js $(SIMW_OUT)/sim_clack.js \
         $(addprefix $(SIMW_OUT)/,index.html sim.js audio-worklet.js)

sim-web-serve: sim-web
	python3 $(SIM)/web/serve.py

$(SIMW_BUILD)/%.d: ;
-include $(shell find $(SIMW_BUILD) -name '*.d' 2>/dev/null)
