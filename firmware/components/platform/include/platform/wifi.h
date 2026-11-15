#pragma once
#include <cstdint>

#include "esp_err.h"

namespace platform {

// WiFi as a station, for fetching the card catalogue and firmwares. It follows M5Stack's
// own Cardputer-ADV firmware (M5Cardputer-UserDemo, CardputerADV branch, main/hal/hal.cpp,
// MIT), which wraps Espressif's station and scan examples and runs WiFi at ESP-IDF's
// default settings on this chip. Two things come from Espressif's station example that
// M5Stack's code leaves out: a few retries before a join is called failed, and saying why
// it failed.
//
// Everything here waits for its answer, some of it for seconds, so call it from a worker
// task and never the UI's. One task at a time.
struct WifiNetwork {
  char ssid[33] = "";
  int8_t rssi = 0;
  bool open = false;  // no password needed
};

enum class WifiFailure : uint8_t {
  None,
  NotFound,       // no such network in range
  WrongPassword,  // it's there, and wouldn't let us in
  NoAddress,      // joined, but was never given an IP address
  Other,
};

// Starts the radio the first time it's called, and again after wifiStop(). WiFi isn't
// started at power-on: it takes tens of kilobytes that writing a card would rather have.
esp_err_t wifiStart();
// Disconnects and stops the radio, which gives most of its memory back. Never deinits,
// as M5Stack's firmware doesn't; the next wifiStart() picks up from here.
void wifiStop();
bool wifiStarted();

// Looks for networks, for a second or two. Fills up to `capacity` of them, strongest
// first, each name once, hidden ones left out. Returns how many, or -1 when the scan
// couldn't be run. Starts the radio if it isn't.
int wifiScan(WifiNetwork* out, int capacity);

// Joins a network and waits for an address, trying up to `tries` times and for `timeoutMs`
// in all, whichever runs out first. `password` is "" for an open network. Starts the radio
// if it isn't, and leaves any network it was on. Never logs the password.
WifiFailure wifiConnect(const char* ssid, const char* password, int tries = 5,
                        uint32_t timeoutMs = 10000);
void wifiDisconnect();
bool wifiConnected();
// The network it's on, "" when none.
void wifiSsid(char* out, int size);
// Signal strength in dBm, 0 when not connected.
int wifiRssi();

}  // namespace platform
