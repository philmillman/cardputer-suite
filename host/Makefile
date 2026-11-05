# Desktop build of the hardware-free firmware components.
# -Wdouble-promotion is an error on purpose: the ESP32-S3 FPU is single
# precision, so a stray double in the audio path would be very slow on device.
CXX ?= clang++
ROOT := ..
COMP := $(ROOT)/firmware/components
INCLUDES := -I$(COMP)/midi/include -I$(COMP)/synth/include -I$(COMP)/seq/include -Itests
CXXFLAGS := -std=c++17 -O2 -g -Wall -Wextra -Wdouble-promotion -Werror=double-promotion $(INCLUDES)
LIB_SRC := $(wildcard $(COMP)/midi/src/*.cpp $(COMP)/synth/src/*.cpp $(COMP)/seq/src/*.cpp)
TEST_SRC := $(wildcard tests/*.cpp)
BUILD := build

.PHONY: all test render bench clean
all: $(BUILD)/run_tests $(BUILD)/render_wav $(BUILD)/bench

$(BUILD)/run_tests: $(LIB_SRC) $(TEST_SRC) $(wildcard $(COMP)/*/include/*/*.h) tests/test.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) $(TEST_SRC) -o $@

$(BUILD)/render_wav: $(LIB_SRC) tools/render_wav.cpp $(wildcard $(COMP)/*/include/*/*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/render_wav.cpp -o $@

$(BUILD)/bench: $(LIB_SRC) tools/bench.cpp $(wildcard $(COMP)/*/include/*/*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/bench.cpp -o $@

test: $(BUILD)/run_tests
	./$(BUILD)/run_tests

clean:
	rm -rf $(BUILD) out

# Renders every simulator take, plus one sequencer demo, into host/out.
render: $(BUILD)/render_wav
	@mkdir -p out
	@for s in strum_mono riff_with_bends poly_chords glitchy_mono; do \
	  python3 tools/tripleplay_sim.py dump $$s out/$$s.txt; \
	done
	@./$(BUILD)/render_wav guitar out/strum_mono.txt 0 out/strum_tidal_strings.wav
	@./$(BUILD)/render_wav guitar out/strum_mono.txt 13 out/strum_six_synths.wav
	@./$(BUILD)/render_wav guitar out/strum_mono.txt 5 out/strum_tine_ep.wav
	@./$(BUILD)/render_wav guitar out/riff_with_bends.txt 10 out/riff_glide_lead.wav
	@./$(BUILD)/render_wav guitar out/riff_with_bends.txt 9 out/riff_round_bass.wav
	@./$(BUILD)/render_wav guitar out/poly_chords.txt 1 out/poly_slow_whale.wav
	@./$(BUILD)/render_wav guitar out/glitchy_mono.txt 2 out/glitchy_no_holdoff.wav
	@./$(BUILD)/render_wav guitar out/glitchy_mono.txt 2 out/glitchy_holdoff_12ms.wav 12
	@./$(BUILD)/render_wav sequencer 5 out/sequencer_demo.wav

bench: $(BUILD)/bench
	./$(BUILD)/bench
