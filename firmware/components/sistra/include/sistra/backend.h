#pragma once
#include <cstdint>

#include "sistra/audio.h"
#include "sistra/import.h"
#include "sistra/player.h"
#include "sistra/pool.h"
#include "sistra/project.h"
#include "sistra/voice.h"

namespace sistra {

struct FileInfo {
  char name[48] = "";
  bool folder = false;
  uint32_t size = 0;
  uint32_t time = 0;  // modification time, as the card has it
};

enum class JobState : uint8_t { Idle, Running, Done };

// A slow job on the board's worker: loading samples into the pool.
struct JobStatus {
  JobState state = JobState::Idle;
  float progress = 0.0f;  // 0..1, of the whole job
  ImportResult result = ImportResult::Ok;
  int poolIndex = -1;  // for a single import, where it went
  int done = 0;        // samples finished, for a batch
  int total = 0;
  char label[40] = "";  // what it's working on
};

// What the Sistra screens need from the board. The firmware implements it; the desktop
// renderer and tests use a fake.
class Backend {
 public:
  virtual ~Backend() = default;

  virtual bool sdReady() const = 0;
  // Lists a folder under kSamplesFolder ("" is the folder itself). Returns how many it
  // found, up to `max`, or -1 when it can't be read.
  virtual int listFolder(const char* path, FileInfo* out, int max) = 0;

  // The pool, for reading. Only the worker writes it, while the audio is paused.
  virtual const Pool& pool() const = 0;
  // Copies kSamplesFolder/`path` into the pool at `rate`, on the worker. One job at a
  // time; false if one is already going.
  virtual bool startImport(const char* path, uint32_t size, uint32_t time, uint16_t rate) = 0;
  virtual JobStatus job() const = 0;
  // Forgets a finished job.
  virtual void clearJob() = 0;

  // The project, shared with the audio task: change it only between lock() and unlock().
  virtual Project& project() = 0;
  virtual void lock() = 0;
  virtual void unlock() = 0;
  // The player, for reading where it is. Ask it things with send().
  virtual const Player& player() const = 0;
  virtual void send(const PlayerCommand& command) = 0;

  // Plays a sample on its own, at unity, over whatever else is playing.
  void preview(const SampleRef& sample) {
    PlayerCommand c;
    c.type = PlayerCommand::Preview;
    c.sample = sample;
    send(c);
  }
  void stopPreview() {
    PlayerCommand c;
    c.type = PlayerCommand::StopPreview;
    send(c);
  }
};

// The pool entry's sound, ready to play. An empty ref for an index out of range.
SampleRef sampleRef(const Pool& pool, int index);

// "kick 01.wav" -> "kick 01"
void displayName(const char* file, char* out, int size);
bool isWavName(const char* name);

}  // namespace sistra
