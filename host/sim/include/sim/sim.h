// What the simulator's window and its stand-in drivers share.
#pragma once
#include <cstdint>
#include <string>

#include "platform/keyboard.h"

namespace sim {

constexpr int kWidth = 240;
constexpr int kHeight = 135;

struct Config {
  std::string firmware;  // "baymud", "sistra" or "cards"
  std::string flashDir;  // NVS and the LittleFS partitions
  std::string sdDir;     // the SD card's root; empty for no card
  std::string otherExe;  // the other firmware's simulator, for switching firmware
  std::string partitionsCsv;  // the firmware's partition table
  int scale = 4;
  bool mic = true;
  bool mute = false;  // no sound card: the audio keeps time, silently
};
Config& config();

// "/sd/x" -> "<sdDir>/x" and the like. Leaves other paths alone.
std::string hostPath(const char* path);
// Adds a mount point, as a LittleFS partition registers one.
void mount(const char* mountPoint, const std::string& hostDir);

// The screen, as RGB888, written by the firmware and shown by the window.
void putPixels(const uint32_t* rgb);  // kWidth * kHeight
void setBacklight(uint8_t level);     // 0-255
void copyPixels(uint32_t* out, uint8_t& backlight);

// Keys from the window to the firmware.
void pushKey(const platform::KeyEvent& event);
bool popKey(platform::KeyEvent& event);

// Starts the firmware's app_main on its own thread.
void startFirmware();
// Restarts the simulator, from any thread: the window closes and the program starts
// itself again with the same arguments.
[[noreturn]] void restart(const char* nextExe = nullptr);
bool restartRequested(std::string& exe);

// Plugs a Workshop Computer in its boot ROM into the USB port, or unplugs it (F1).
void togglePicoboot();

// Everything the speaker plays, for --record.
void recordAudio(const int16_t* mono, int frames);

// MIDI in and out: a virtual port on this computer that DAWs and synths see.
bool midiBegin(const char* name);
void midiSend(const uint8_t* bytes, int length);
using MidiByteHandler = void (*)(const uint8_t* bytes, int length);
void midiOnReceive(MidiByteHandler handler);

}  // namespace sim
