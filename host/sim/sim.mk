# The desktop simulator: each firmware's own app_main and firmware/main sources, with the
# board's drivers swapped for a window, the sound card, CoreMIDI and folders. Included from
# host/Makefile; sim/README.md says how to use it.
#
#   make sim-baymud     builds build/sim_baymud and runs it
#   make sim            builds all of them
SIM := sim
SIM_BUILD := $(BUILD)/sim
SIM_OUT := $(abspath out/sim)
FW := $(ROOT)/firmware
SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS := $(shell sdl2-config --libs 2>/dev/null)

# The simulator's headers come first, so its display, keyboard and audio stand in for the
# board's, and its ESP-IDF and FreeRTOS headers for the real ones.
SIM_INCLUDES := -I$(SIM)/include $(INCLUDES) -Itools -I$(COMP)/platform/include -I$(FW)/main
SIM_CXXFLAGS := -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-parameter -MMD -MP $(SIM_INCLUDES) $(SDL_CFLAGS)
SIM_LIBS := $(SDL_LIBS) -lcurl -framework CoreMIDI -framework CoreFoundation

# Shared by every front end, then the desktop's own: SDL, CoreMIDI, curl, the fake Computer.
SIM_CORE_SRC := $(wildcard $(SIM)/src/*.cpp)
SIM_DESKTOP_SRC := $(filter-out $(SIM)/src/desktop/main.cpp,$(wildcard $(SIM)/src/desktop/*.cpp))
SIM_DRIVER_OBJ := $(patsubst $(SIM)/src/%.cpp,$(SIM_BUILD)/sim/%.o,$(SIM_CORE_SRC) $(SIM_DESKTOP_SRC))
# The firmware's sources, each built with sim/fs.h first so its /sd and /data paths land in
# the simulator's folders.
sim_fw_obj = $(patsubst $(ROOT)/%.cpp,$(SIM_BUILD)/fw/%.o,$(1))
SIM_LIB_OBJ := $(call sim_fw_obj,$(LIB_SRC))

SIM_BAYMUD_SRC := $(addprefix $(FW)/main/app/,app_main.cpp board_system.cpp engine.cpp storage.cpp \
                    motion_task.cpp)
SIM_SISTRA_SRC := $(addprefix $(FW)/main/sistra/,sistra_main.cpp sistra_engine.cpp sistra_files.cpp \
                    sistra_store.cpp sistra_system.cpp sistra_bench.cpp) $(FW)/main/app/motion_task.cpp
SIM_CLACK_SRC := $(addprefix $(FW)/main/clack/,clack_main.cpp clack_engine.cpp clack_store.cpp \
                   clack_system.cpp clack_bench.cpp) $(addprefix $(FW)/main/app/,motion_task.cpp storage.cpp)
# Clackputer's sounds, built into it as on the board.
SIM_CLACK_SAMPLES := $(COMP)/clack/assets/samples.bin
SIM_CARDS_SRC := $(addprefix $(FW)/main/cards/,cards_main.cpp cards_keyboard.cpp cards_net.cpp \
                   cards_store.cpp cards_system.cpp cards_worker.cpp eightmu.cpp)

$(SIM_BUILD)/fw/%.o: $(ROOT)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(SIM_CXXFLAGS) -include $(SIM)/include/sim/fs.h -c $< -o $@

$(SIM_BUILD)/clack_samples.o: $(FW)/main/clack/clack_samples.S $(SIM_CLACK_SAMPLES)
	@mkdir -p $(dir $@)
	$(CXX) -DCLACK_SAMPLES_FILE='"$(abspath $(SIM_CLACK_SAMPLES))"' -c $< -o $@

$(SIM_BUILD)/sim/%.o: $(SIM)/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(SIM_CXXFLAGS) -c $< -o $@

# desktop/main.cpp once per firmware: which one, its partition table and its default folders. Bay
# Mud and Workshop Cardputer share a board, so they share its flash, as on the real one.
$(SIM_BUILD)/main_%.o: $(SIM)/src/desktop/main.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(SIM_CXXFLAGS) -DSIM_FIRMWARE='"$*"' -DSIM_TITLE='"$(SIM_TITLE_$*)"' \
	  -DSIM_PARTITIONS='"$(abspath $(SIM_PARTITIONS_$*))"' \
	  -DSIM_DEFAULT_FLASH='"$(SIM_OUT)/$(SIM_BOARD_$*)"' -DSIM_DEFAULT_SD='"$(SIM_OUT)/sd"' \
	  -c $< -o $@

SIM_TITLE_baymud := Bay Mud
SIM_PARTITIONS_baymud := $(FW)/partitions.csv
SIM_BOARD_baymud := board

$(BUILD)/sim_baymud: $(SIM_BUILD)/main_baymud.o $(SIM_DRIVER_OBJ) $(SIM_LIB_OBJ) $(call sim_fw_obj,$(SIM_BAYMUD_SRC))
	$(CXX) $^ $(SIM_LIBS) -o $@

# Sistra Cardputer has a board of its own: its partition table gives the flash to samples.
SIM_TITLE_sistra := Sistra Cardputer
SIM_PARTITIONS_sistra := $(FW)/partitions_sistra.csv
SIM_BOARD_sistra := sistra-board

$(BUILD)/sim_sistra: $(SIM_BUILD)/main_sistra.o $(SIM_DRIVER_OBJ) $(SIM_LIB_OBJ) $(call sim_fw_obj,$(SIM_SISTRA_SRC))
	$(CXX) $^ $(SIM_LIBS) -o $@

# So does Clackputer, whose table has one big app slot.
SIM_TITLE_clack := Clackputer
SIM_PARTITIONS_clack := $(FW)/partitions_clackputer.csv
SIM_BOARD_clack := clack-board

$(BUILD)/sim_clack: $(SIM_BUILD)/main_clack.o $(SIM_DRIVER_OBJ) $(SIM_LIB_OBJ) $(call sim_fw_obj,$(SIM_CLACK_SRC)) $(SIM_BUILD)/clack_samples.o
	$(CXX) $^ $(SIM_LIBS) -o $@

# Workshop Cardputer is in the other app slot of Bay Mud's board.
SIM_TITLE_cards := Workshop Cardputer
SIM_PARTITIONS_cards := $(FW)/partitions.csv
SIM_BOARD_cards := board

$(BUILD)/sim_cards: $(SIM_BUILD)/main_cards.o $(SIM_DRIVER_OBJ) $(SIM_LIB_OBJ) $(call sim_fw_obj,$(SIM_CARDS_SRC))
	$(CXX) $^ $(SIM_LIBS) -o $@

.PHONY: sim sim-baymud sim-sistra sim-clack sim-cards sim-sd
sim: $(BUILD)/sim_baymud $(BUILD)/sim_sistra $(BUILD)/sim_clack $(BUILD)/sim_cards

sim-baymud: $(BUILD)/sim_baymud $(BUILD)/sim_cards sim-sd
	./$(BUILD)/sim_baymud $(ARGS)

sim-sistra: $(BUILD)/sim_sistra sim-sd
	./$(BUILD)/sim_sistra $(ARGS)

# No SD card: Clackputer doesn't use one.
sim-clack: $(BUILD)/sim_clack
	./$(BUILD)/sim_clack --no-sd --no-mic $(ARGS)

# Bay Mud's mode menu restarts into it, as on the board, so it's built alongside.
sim-cards: $(BUILD)/sim_cards $(BUILD)/sim_baymud sim-sd
	./$(BUILD)/sim_cards $(ARGS)

# The simulated SD card, made once with what a card for these firmwares has on it: the
# device charts, the synth profiles and the demo projects and samples.
sim-sd: $(SIM_OUT)/sd/.made
$(SIM_OUT)/sd/.made:
	@mkdir -p $(SIM_OUT)/sd
	@cp -R $(ROOT)/midi $(ROOT)/profiles $(SIM_OUT)/sd/
	@cp -R $(filter-out %.md,$(wildcard $(ROOT)/demos/*)) $(SIM_OUT)/sd/
	@touch $@
	@echo "Made the simulator's SD card in $(SIM_OUT)/sd"

# Header dependencies, which make mustn't try to build.
$(SIM_BUILD)/%.d: ;
-include $(shell find $(SIM_BUILD) -name '*.d' 2>/dev/null)
