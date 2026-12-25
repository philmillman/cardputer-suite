#pragma once
#include <cstdint>

#include "clack/key_player.h"
#include "clack/looper.h"
#include "clack/params.h"
#include "clack/songs.h"
#include "esp_err.h"
#include "midi/event.h"
#include "platform/audio_out.h"
#include "platform/keyboard.h"

namespace clack_fw {

// The audio task, which runs the looper and the engine once per 64-frame block; the key task,
// which reads the keyboard and plays what's played without waiting for the screen; and the
// MIDI going each way over USB.
struct EngineStats {
  bool audioRunning = false;
  int cpuAverage = 0;  // percent of an audio block's time
  int cpuPeak = 0;
  int voices = 0;
  uint32_t usbEvents = 0;
  int stackAudio = -1;
  uint32_t keyMicros = 0;  // the longest a key has waited for the audio task
};

platform::AudioOut& audio();
// Called on the TinyUSB task.
void onUsbMidi(const midi::Event& event, void* context);

// Finds the built-in sounds and makes the engine ready. Before anything below.
esp_err_t soundBegin();
esp_err_t audioStart();
// Starts reading `keyboard`, which must last. It's the key task's from then on.
esp_err_t keysStart(platform::Keyboard& keyboard);
// The next key for the screens. Call from the UI task only, as the rest here.
bool nextKey(clack::KeyEvent& event);

clack::Params& params();
clack::Looper& looper();
clack::KeyPlayer& player();
clack::Board& board();
EngineStats engineStats();

}  // namespace clack_fw
