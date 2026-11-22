#pragma once
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "midi/event.h"
#include "ui/seq_mode.h"

// Stands in for the board in Sequencer mode: keeps project files in memory, counts lock
// depth so tests can check the lock is balanced, and records MIDI the sequencer sends.
class FakeSeq : public ui::SeqBackend, public midi::Sink {
 public:
  void lock() override { ++depth; }
  void unlock() override { --depth; }
  uint64_t nowMicros() override { return now; }
  void setSynth(const ui::SynthSetup& s) override {
    synth = s;
    preset = s.fxPreset;
    ++synthSends;
  }
  int fileSize(int slot) override {
    auto it = files.find(slot);
    return it == files.end() ? -1 : static_cast<int>(it->second.size());
  }
  bool writeFile(int slot, const uint8_t* data, int size) override {
    if (depth != 0) lockedWrites++;
    files[slot].assign(data, data + size);
    return true;
  }
  int readFile(int slot, uint8_t* out, int capacity) override {
    auto it = files.find(slot);
    if (it == files.end()) return -1;
    const int n = std::min(capacity, static_cast<int>(it->second.size()));
    std::copy(it->second.begin(), it->second.begin() + n, out);
    return n;
  }
  int listSdProjects(SdName* out, int max) override {
    if (!sdCard) return -1;
    int n = 0;
    for (const auto& [name, bytes] : sdFiles) {  // a std::map is in name order already
      if (n == max) break;
      if (out) std::snprintf(out[n].text, sizeof(out[n].text), "%s", name.c_str());
      ++n;
    }
    return n;
  }
  int sdProjectSize(const char* name) override {
    auto it = sdFiles.find(name);
    return !sdCard || it == sdFiles.end() ? -1 : static_cast<int>(it->second.size());
  }
  bool writeSdProject(const char* name, const uint8_t* data, int size) override {
    if (!sdCard) return false;
    if (depth != 0) lockedWrites++;
    sdFiles[name].assign(data, data + size);
    return true;
  }
  int readSdProject(const char* name, uint8_t* out, int capacity) override {
    auto it = sdFiles.find(name);
    if (!sdCard || it == sdFiles.end()) return -1;
    const int n = std::min(capacity, static_cast<int>(it->second.size()));
    std::copy(it->second.begin(), it->second.begin() + n, out);
    return n;
  }
  void send(const midi::Event& e) override { sent.push_back(e); }

  int depth = 0;
  int lockedWrites = 0;
  uint64_t now = 0;
  int preset = -1;  // the effects preset last sent
  ui::SynthSetup synth;
  int synthSends = 0;
  std::map<int, std::vector<uint8_t>> files;
  bool sdCard = true;
  std::map<std::string, std::vector<uint8_t>> sdFiles;
  std::vector<midi::Event> sent;
};
