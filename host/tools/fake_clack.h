#pragma once
// Clackputer on a fake board: its pages, key player, looper and engine as the firmware puts
// them together, with files in memory and time that moves a block at a time.
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "clack/key_player.h"
#include "clack/pages.h"
#include "clack/songs.h"
#include "clack_rig.h"
#include "fake_system.h"
#include "ui/app.h"

class FakeClackBoard : public clack::Board {
 public:
  explicit FakeClackBoard(ClackRig& rig) : rig_(rig) {}
  void send(const clack::Command& c) override { rig_.looper.command(c, 0); }
  void pause() override { ++pauses, ++held; }
  void resume() override { --held; }
  float takePeak(int loop) override { return rig_.engine.takePeak(loop); }
  int readFile(const char* name, uint8_t* out, int capacity) override {
    const auto f = files.find(name);
    if (f == files.end()) return -1;
    const int size = static_cast<int>(f->second.size());
    if (!out) return size;
    if (size > capacity) return -1;
    std::memcpy(out, f->second.data(), f->second.size());
    return size;
  }
  bool writeFile(const char* name, const uint8_t* data, int size) override {
    writtenWhileHeld = writtenWhileHeld && held > 0;
    if (full) return false;
    files[name].assign(data, data + size);
    ++writes;
    return true;
  }
  bool removeFile(const char* name) override { return files.erase(name) > 0; }

  std::map<std::string, std::vector<uint8_t>> files;
  bool full = false;
  int pauses = 0;
  int held = 0;
  int writes = 0;
  bool writtenWhileHeld = true;

 private:
  ClackRig& rig_;
};

struct ClackUi {
  ClackUi() : app(system, clack::kAppOptions) {
    system.s.freeHeap = 92 * 1024;
    system.s.minFreeHeap = 71 * 1024;
    pages.addTo(app);
    songs.begin();
    settle();
  }
  // Lets `ms` go by, drawing as often as the board does.
  void wait(int ms) {
    for (int i = 0; i < ms / 2; ++i) {
      rig.block();
      now += 2;
      if (now % 40 == 0) {
        settle();
        draw();
      }
    }
    settle();
  }
  void settle() {
    app.tick(now);
    songs.tick(now);
    player.setFocus(pages.focus(app));
  }
  void event(const clack::KeyEvent& e) {
    clack::Command c;
    if (player.key(e, c)) {
      board.send(c);
    } else {
      ui::RawKey raw;
      raw.key = e.key;
      raw.pressed = e.pressed;
      raw.fn = e.fn;
      raw.shift = e.shift;
      app.handleKey(raw);
    }
    rig.block();
    now += 2;
    settle();
  }
  static clack::KeyEvent eventFor(const std::string& word) {
    clack::KeyEvent e;
    std::string rest = word;
    const auto take = [&](const char* prefix, bool& held) {
      const size_t n = std::strlen(prefix);
      if (rest.size() > n && rest.compare(0, n, prefix) == 0) {
        held = true;
        rest = rest.substr(n);
      }
    };
    take("fn+", e.fn);
    take("shift+", e.shift);
    take("ctrl+", e.ctrl);
    take("opt+", e.opt);
    take("alt+", e.alt);
    static const std::map<std::string, char> kNames = {
        {"up", ';'}, {"down", '.'}, {"left", ','}, {"right", '/'}, {"enter", ui::kKeyEnter},
        {"del", ui::kKeyDelete}, {"back", '`'}, {"tab", ui::kKeyTab}, {"space", ' '},
        {"inc", '='}, {"dec", '-'}};
    const auto name = kNames.find(rest);
    e.key = name == kNames.end() ? rest[0] : name->second;
    return e;
  }
  void press(const std::string& word) { event(eventFor(word)); }
  void release(const std::string& word) {
    clack::KeyEvent e = eventFor(word);
    e.pressed = false;
    event(e);
  }
  // Presses and lets go of each: "tab down fn+1 shift+q opt+a". Each takes `ms`.
  void keys(const std::string& script, int ms = 20) {
    size_t at = 0;
    while (at < script.size()) {
      const size_t end = std::min(script.find(' ', at), script.size());
      if (end > at) {
        const std::string word = script.substr(at, end - at);
        press(word);
        wait(ms - 4);
        release(word);
      }
      at = end + 1;
    }
  }
  // Four hits on a loop, two seconds long: 120 BPM, near enough.
  void record(int loop, const std::string& pads) {
    keys(std::to_string(loop + 1));
    for (const char c : pads) {
      if (c == ' ') {
        wait(250);
      } else {
        press(std::string(1, c));
        wait(120);
        release(std::string(1, c));
        wait(126);
      }
    }
    keys(std::to_string(loop + 1));
  }
  void draw() { app.draw(canvas); }

  FakeSystem system;
  ClackRig rig;
  FakeClackBoard board{rig};
  clack::Songs songs{board, rig.looper, rig.params};
  clack::Pages pages{clack::Desk{rig.params, rig.looper, songs, board}};
  clack::KeyPlayer player;
  ui::App app;
  ui::Canvas canvas;
  uint32_t now = 1000;
};
