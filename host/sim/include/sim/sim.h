// What the simulator's front ends (the desktop window, the browser page) and its stand-in
// drivers share.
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
  bool restarted = false;  // started again by the firmware, not by a person
};
Config& config();

// "/sd/x" -> "<sdDir>/x" and the like. Leaves other paths alone.
std::string hostPath(const char* path);
// Adds a mount point, as a LittleFS partition registers one.
void mount(const char* mountPoint, const std::string& hostDir);

// The screen, as RGB888, written by the firmware and shown by the front end.
void putPixels(const uint32_t* rgb);  // kWidth * kHeight
void setBacklight(uint8_t level);     // 0-255
void copyPixels(uint32_t* out, uint8_t& backlight);
uint32_t frameCount();  // goes up with every change
// How bright the screen looks at a backlight level, 0-1. The backlight is an LED driven
// by PWM, and eyes see its light by lightness, not by how long it's on: half the light
// looks about three-quarters as bright (CIE 1976 L*).
float perceivedBacklight(uint8_t level);

// Keys from the front end to the firmware. An arrow is the Cardputer's arrow key with Fn
// held for it. The row and column are filled in from the key.
void pushKey(const platform::KeyEvent& event, bool arrow);
bool popKey(platform::KeyEvent& event);
bool place(char key, uint8_t& row, uint8_t& col);

// The board's motion, for the stand-in IMU: how far it's tilted, in degrees (right edge
// down and top edge down are +), and a shake.
void setTilt(float rollDegrees, float pitchDegrees);
void shake();
void tilt(float& rollDegrees, float& pitchDegrees);
// True once for each shake() since the last call.
bool takeShake();

// Starts the firmware's app_main on its own thread.
void startFirmware();
// Restarts the simulator, from any thread: the front end starts the firmware over.
[[noreturn]] void restart(const char* nextExe = nullptr);
bool restartRequested(std::string& exe);
// A script finished.
bool quitRequested();

// Plays a script of keys, waits and screenshots, then asks to quit (README.md).
void runScript(std::string script);

// Plugs a Workshop Computer in its boot ROM into the USB port, or unplugs it (F1).
void togglePicoboot();

// Everything the speaker plays, for --record.
bool startRecording(const std::string& path);
void recordAudio(const int16_t* mono, int frames);
void finishRecording();

// MIDI in and out: a virtual port on this computer that DAWs and synths see, or in a
// browser, the ports picked on the page.
bool midiBegin(const char* name);
void midiSend(const uint8_t* bytes, int length);
using MidiByteHandler = void (*)(const uint8_t* bytes, int length);
void midiOnReceive(MidiByteHandler handler);

}  // namespace sim
