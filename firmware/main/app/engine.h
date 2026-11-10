#pragma once
#include <cstdint>

#include "midi/event.h"
#include "platform/audio_out.h"
#include "ui/guitar_synth.h"
#include "ui/lfo_mode.h"
#include "ui/seq_mode.h"
#include "ui/settings.h"

namespace app {

// The audio and sequencer tasks for the running mode, and the MIDI coming in from USB, DIN
// and Bluetooth. Only the running mode's engines are started.
struct EngineStats {
  bool audioRunning = false;
  int cpuAverage = 0;  // percent of an audio block's time
  int cpuPeak = 0;
  int voices = 0;
  uint32_t usbEvents = 0;
  uint32_t dinEvents = 0;
  uint32_t bleEvents = 0;
  int stackAudio = -1;
  int stackSequencer = -1;
};

platform::AudioOut& audio();
bool modeUsesAudio(ui::Mode mode);

// Call before starting USB, so sends go to the right driver.
void engineSetUsbHost(bool host);
void onUsbMidi(const midi::Event& event, void* context);
void onDinMidi(const midi::Event& event, void* context);
void onBleMidi(const midi::Event& event, void* context);
bool usbSend(const midi::Event& event);

// Sings "Bay Mud" once audio has begun, starting at `startAtMs` on the esp_timer clock in
// ms. It runs on its own task and frees its memory when done; the audio task waits for it.
void playStartupSound(uint32_t startAtMs);
void engineStart(ui::Mode mode);
// The audio engine as the Guitar Synth screens see it. Call from the UI task only.
ui::SynthBackend& synthBackend();
// MIDI from USB, DIN and Bluetooth, for the Guitar Synth log, program change and learn. Realtime
// messages aren't passed on.
bool popUiMidi(midi::Event& event, ui::MidiSource& source);
// Sequencer mode's state, shared with the sequencer task under its lock.
ui::SeqMode& seqMode();
// LFO mode's state, on the same sequencer task and lock.
ui::LfoMode& lfoMode();
void enginePanic();
EngineStats engineStats();

}  // namespace app
