#pragma once
#include <cstdint>

#include "clack/looper.h"
#include "clack/params.h"

namespace clack {

// What the songs and screens need from the board. The firmware implements it; the simulator,
// the desktop renderer and the tests have their own.
class Board {
 public:
  virtual ~Board() = default;
  // Hands something to the audio task.
  virtual void send(const Command& c) = 0;
  // Holds the audio task still, in silence, while the song is read or changed. Writing
  // flash would stall it anyway.
  virtual void pause() = 0;
  virtual void resume() = 0;
  // The loudest a loop has been since the last call, 0..1.
  virtual float takePeak(int loop) = 0;

  // Whole files. With `out` null, just the size. -1 when there isn't one that fits.
  virtual int readFile(const char* name, uint8_t* out, int capacity) = 0;
  virtual bool writeFile(const char* name, const uint8_t* data, int size) = 0;
  virtual bool removeFile(const char* name) = 0;
};

// The songs kept on the board: sixteen places, and the working copy, which is kept as you
// go and is there again at the next start.
class Songs {
 public:
  static constexpr int kSlots = 16;
  static constexpr int kNameLength = 16;

  Songs(Board& board, Looper& looper, Params& params)
      : board_(board), looper_(looper), params_(params) {}

  // Opens the working copy, and finds what's in the places.
  void begin();
  // Keeps the working copy, once the music has stopped and nothing's been played for a few
  // seconds, since saving stops the sound.
  void tick(uint32_t nowMs);

  bool used(int slot) const { return names_[slot][0] != '\0'; }
  const char* name(int slot) const { return names_[slot]; }
  // The place the song in hand came from or was saved to, or -1.
  int current() const { return current_; }
  // Whether the song in hand has changed since.
  bool changed() const;
  bool playing() const { return looper_.playing(); }

  // These stop the music. False if it couldn't be done, and error() says why.
  bool save(int slot, const char* name);
  bool open(int slot);
  bool erase(int slot);
  void newSong();
  const char* error() const { return error_; }

 private:
  bool write(const char* file, int slot, const char* name);
  bool read(const char* file, int& slot, char* name);
  void settle();
  static void fileFor(int slot, char* out, int size);

  Board& board_;
  Looper& looper_;
  Params& params_;
  char names_[kSlots][kNameLength + 1] = {};
  int current_ = -1;
  const char* error_ = "";
  uint32_t edits_ = 0;
  uint32_t version_ = 0;
  // The working copy: what's in it, and since when nothing has happened.
  uint32_t keptEdits_ = 0;
  uint32_t keptVersion_ = 0;
  uint32_t seenEdits_ = 0;
  uint32_t seenVersion_ = 0;
  uint32_t seenStrikes_ = 0;
  uint32_t quietSince_ = 0;
};

}  // namespace clack
