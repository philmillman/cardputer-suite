#pragma once
#include <cstdint>

#include "esp_err.h"
#include "midi/event.h"
#include "platform/audio_out.h"

namespace sistra_fw {

// The audio task, which runs the sequencer, the voices and the mixer once per 64-frame
// block, and the MIDI coming in over USB.
struct EngineStats {
  bool audioRunning = false;
  int cpuAverage = 0;  // percent of an audio block's time
  int cpuPeak = 0;
  int voices = 0;
  uint32_t usbEvents = 0;
  int stackAudio = -1;
};

platform::AudioOut& audio();
// Called on the TinyUSB task.
void onUsbMidi(const midi::Event& event, void* context);
esp_err_t engineStart();
EngineStats engineStats();

}  // namespace sistra_fw
