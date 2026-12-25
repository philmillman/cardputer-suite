#pragma once
// Clackputer's looper and engine run as the audio task runs them, with a player at the
// keys, for the tests and the renders.
#include <cstdint>
#include <memory>
#include <vector>

#include "clack/engine.h"
#include "clack/looper.h"
#include "clack/params.h"
#include "clack_bank.h"

struct ClackRig {
  clack::Params params;
  clack::Engine engine;
  clack::Looper looper{clackBank(), engine, params};
  int64_t frame = 0;  // at the start of the next block
  std::vector<int16_t> out;
  // The block each hit was heard in, by loop.
  std::vector<int64_t> heard[clack::kLoops];
  uint32_t strikes[clack::kLoops] = {};
  std::vector<midi::Event> sent;
  std::vector<int64_t> sentAt;
  bool keepAudio = false;

  ClackRig() {
    engine.prepare();
    // The tests count hits, so each plays the same unless they say otherwise.
    params.set(clack::SongParam::Humanize, 0);
  }

  void block() {
    looper.process();
    int16_t mix[clack::kBlockFrames];
    engine.render(mix);
    if (keepAudio) out.insert(out.end(), mix, mix + clack::kBlockFrames);
    for (int l = 0; l < clack::kLoops; ++l) {
      const uint32_t now = looper.strikes(l);
      for (; strikes[l] != now; ++strikes[l]) heard[l].push_back(frame);
    }
    midi::Event e;
    while (looper.takeMidi(e)) {
      sent.push_back(e);
      sentAt.push_back(frame);
    }
    frame += clack::kBlockFrames;
  }
  // Plays on to the block that `at` falls in.
  void until(int64_t at) {
    while (frame + clack::kBlockFrames <= at) block();
  }
  // Something done at frame `at`, noticed at the start of the block after it.
  void send(int64_t at, clack::Command::Type type, int index = 0, int value = 0) {
    until(at);
    if (at > frame) block();
    clack::Command c;
    c.type = type;
    c.index = static_cast<uint8_t>(index);
    c.value = static_cast<uint8_t>(value);
    looper.command(c, static_cast<int>(frame - at));
    // A live hit isn't one the loops played.
    for (int l = 0; l < clack::kLoops; ++l) strikes[l] = looper.strikes(l);
  }
  void hit(int64_t at, char key, int64_t held = 1600, int velocity = clack::kPlainVelocity) {
    const int pad = clack::padForKey(key);
    send(at, clack::Command::PadOn, pad, velocity);
    send(at + held, clack::Command::PadOff, pad);
  }
  void tap(int64_t at, int loop) { send(at, clack::Command::Tap, loop); }
};
