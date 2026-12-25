# Desktop build of the hardware-free firmware components.
# -Wdouble-promotion is an error on purpose: the ESP32-S3 FPU is single
# precision, so a stray double in the audio path would be very slow on device.
CXX ?= clang++
ROOT := ..
COMP := $(ROOT)/firmware/components
INCLUDES := -I$(COMP)/midi/include -I$(COMP)/motion/include -I$(COMP)/synth/include -I$(COMP)/seq/include \
            -I$(COMP)/ui/include -I$(COMP)/cards/include -I$(COMP)/sistra/include \
            -I$(COMP)/clack/include -Itests
CXXFLAGS := -std=c++17 -O2 -g -Wall -Wextra -Wdouble-promotion -Werror=double-promotion $(INCLUDES)
LIB_SRC := $(wildcard $(COMP)/midi/src/*.cpp $(COMP)/motion/src/*.cpp $(COMP)/synth/src/*.cpp $(COMP)/seq/src/*.cpp \
                     $(COMP)/ui/src/*.cpp $(COMP)/cards/src/*.cpp $(COMP)/sistra/src/*.cpp $(COMP)/clack/src/*.cpp)
LIB_HDR := $(wildcard $(COMP)/*/include/*/*.h $(COMP)/*/src/*.h) $(wildcard tools/*.h tests/*.h)
TEST_SRC := $(wildcard tests/*.cpp)
BUILD := build

.PHONY: all test render bench ui sting manual clean cards-check demos adpcm clack-kits
all: $(BUILD)/run_tests $(BUILD)/render_wav $(BUILD)/bench $(BUILD)/ui_render

$(BUILD)/run_tests: $(LIB_SRC) $(TEST_SRC) $(LIB_HDR) tests/test.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -DSISTRA_CHECK_WINDOW $(LIB_SRC) $(TEST_SRC) -o $@

$(BUILD)/render_wav: $(LIB_SRC) tools/render_wav.cpp $(LIB_HDR)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/render_wav.cpp -o $@

$(BUILD)/bench: $(LIB_SRC) tools/bench.cpp $(LIB_HDR)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/bench.cpp -o $@

$(BUILD)/ui_render: $(LIB_SRC) tools/ui_render.cpp $(LIB_HDR)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/ui_render.cpp -o $@

$(BUILD)/clack_render: $(LIB_SRC) tools/clack_render.cpp $(LIB_HDR)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/clack_render.cpp -o $@

test: $(BUILD)/run_tests
	./$(BUILD)/run_tests

$(BUILD)/make_demos: $(LIB_SRC) tools/make_demos.cpp $(LIB_HDR)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/make_demos.cpp -o $@

# The demo projects the SD card page offers, in ../demos as the card has them, made with the
# firmwares' own encoders, and renders of both in host/out to listen to.
demos: $(BUILD)/make_demos
	@mkdir -p out $(ROOT)/demos/baymud/projects $(ROOT)/demos/sistra/projects
	@./$(BUILD)/make_demos $(ROOT)/demos out

# The Sistra demo from 16-bit and from IMA ADPCM samples, in host/out, to hear what ADPCM
# would cost (issue #6).
adpcm: $(BUILD)/make_demos
	@mkdir -p out
	@./$(BUILD)/make_demos $(ROOT)/demos out adpcm

$(BUILD)/cards_check: $(LIB_SRC) tools/cards_check.cpp $(LIB_HDR)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(LIB_SRC) tools/cards_check.cpp -o $@

# Runs the firmware's own UF2 check over every .uf2 under DIR, to see which real files it
# would refuse. Fill a folder with tools/fetch_cards.py first:
#   make cards-check DIR=/Volumes/SDCARD/wscards/uf2
cards-check: $(BUILD)/cards_check
	./$(BUILD)/cards_check $(DIR)

clean:
	rm -rf $(BUILD) out

# Renders every simulator take, a sequencer demo, and Sistra Cardputer and Clackputer demos
# into host/out.
render: $(BUILD)/render_wav $(BUILD)/clack_render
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
	@./$(BUILD)/render_wav sistra out/sistra_demo.wav
	@./$(BUILD)/clack_render demo out/clack_demo.wav

# Clackputer's kits, a WAV of each in host/out, every pad low to high.
clack-kits: $(BUILD)/clack_render
	@mkdir -p out
	@./$(BUILD)/clack_render kits out

bench: $(BUILD)/bench
	./$(BUILD)/bench

# Renders every UI scenario in tools/ui_render.cpp to host/out/ui, at twice the size.
ui: $(BUILD)/ui_render
	@mkdir -p out/ui
	@./$(BUILD)/ui_render out/ui 2

# The startup sound, to host/out/sting.wav.
sting: $(BUILD)/render_wav
	@mkdir -p out
	@./$(BUILD)/render_wav sting out/sting.wav

# The user manuals: bay-mud-manual.pdf, workshop-manual.pdf, sistra-manual.pdf and
# clackputer-manual.pdf in docs/, and all of them as web pages in out/manual/site for the web
# flasher.
# Needs reportlab, fonttools and Pillow.
manual: $(BUILD)/ui_render
	python3 tools/make_manual.py

# The desktop simulator.
include sim/sim.mk
include sim/web.mk
include synth-web/synth-web.mk
