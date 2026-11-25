#pragma once
#include <cstdint>

#include "sistra/audio.h"
#include "sistra/capture.h"
#include "sistra/import.h"
#include "sistra/player.h"
#include "sistra/pool.h"
#include "sistra/project.h"
#include "sistra/voice.h"

namespace sistra {

constexpr const char* kProjectsFolder = "/sistra/projects";
constexpr const char* kWorkingCopy = "/sistra/working.sis";
constexpr const char* kProjectExtension = ".sis";
constexpr int kProjectNameLength = 24;
constexpr const char* kRecordingsFolder = "rec";  // under kSamplesFolder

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
  char label[40] = "";  // what it's working on, for the screens
  // The new file a crop or recording made, under kSamplesFolder. Not the label, which can
  // be too short for it.
  char path[kPathLength] = "";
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
  // time; false if one is already going. Samples whose path hashes are in `keep` stay.
  virtual bool startImport(const char* path, uint32_t size, uint32_t time, uint16_t rate,
                           const uint32_t* keep = nullptr, int keepCount = 0) = 0;
  // Makes sure every used slot's file is in the pool, loading those that aren't or have
  // changed, keeping all of them. For opening a project.
  virtual bool startLoadSlots(const SampleSlot* slots, int count) = 0;
  // Writes frames `from` to `to` of `path`'s copy in the pool, at `rate`, to a new WAV
  // beside it (see cropPath), and loads that into the pool, leaving `keep` alone. When
  // it's done, job().path is the new file's path.
  virtual bool startCrop(const char* path, uint16_t rate, uint32_t from, uint32_t to,
                         const uint32_t* keep, int keepCount) = 0;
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
  // Points a slot at its sound in the pool. With the project locked.
  virtual void setSample(int slot, const SampleRef& sample) = 0;
  virtual uint64_t nowMicros() const = 0;

  // Projects on the SD card, in kProjectsFolder, named without the extension. The name ""
  // is the working copy, kept as you go.
  virtual int listProjects(FileInfo* out, int max) = 0;
  // Returns the size read, or -1. With `out` null, just the size.
  virtual int readProject(const char* name, uint8_t* out, int capacity) = 0;
  virtual bool writeProject(const char* name, const uint8_t* data, int size) = 0;

  // Recording, to the next free kRecordingsFolder/rec-NNN.wav. It's a job on the worker:
  // while it runs, job().progress is how full the 60 seconds are, and when it's done,
  // job().path is the new file's path under kSamplesFolder.
  virtual bool hasMic() const = 0;
  virtual bool startRecording(RecordSource source, float threshold) = 0;
  virtual void stopRecording() = 0;
  virtual Capture::State recordState() const = 0;
  virtual uint32_t recordedFrames() const = 0;
  // The input meter: the chosen source's loudest frame since the last call, 0..1.
  virtual void listen(RecordSource source) = 0;
  virtual float takeInputPeak() = 0;
  virtual void setMicGain(uint8_t db) = 0;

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
