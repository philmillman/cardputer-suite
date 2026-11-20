#pragma once
#include <cstdint>

#include "seq/tap_tempo.h"
#include "sistra/backend.h"
#include "sistra/project.h"
#include "sistra/samples_screen.h"

namespace sistra {

// What every Sistra page shares: the selected track and step, editing the project with
// it locked, the pads, recording, and the project's file and samples. Lives on the UI
// task.
class Studio : public SampleTarget {
 public:
  explicit Studio(Backend& backend) : backend_(backend) {}

  Backend& backend() { return backend_; }
  const Project& project() const { return backend_.project(); }
  const Player& player() const { return backend_.player(); }

  // Holds the project for the audio task's sake, for as long as it's in scope.
  class Edit {
   public:
    explicit Edit(Studio& s) : s_(s) { s_.backend_.lock(); }
    ~Edit() {
      s_.backend_.unlock();
      s_.changed();
    }
    Project& project() { return s_.backend_.project(); }

   private:
    Studio& s_;
  };

  // Reads the working copy and starts loading its samples. Call once at start-up.
  void begin();
  // Saves the working copy a few seconds after the last change, and points the player at
  // samples once they've loaded.
  void tick(uint32_t nowMs);
  void changed();
  bool dirty() const { return dirty_; }

  int track() const { return track_; }
  void selectTrack(int track);
  // The pattern on screen: the one playing.
  int pattern() const { return backend_.player().pattern(); }
  int length() const { return project().lengths[pattern()][track_]; }

  // ---- Steps ----
  const Step* step(int index) const;
  void toggleStep(int index);
  // Changes a field of a step, making it if needed.
  enum class Field : uint8_t { Velocity, Gate, Probability, Ratchet, Nudge, kCount };
  void changeStep(int index, Field field, int delta);
  static int fieldValue(const Step& s, Field f);
  static const char* fieldName(Field f);
  void changeLock(int index, Param p, int delta);
  void clearLock(int index, Param p);
  void clearTrack();
  void copyPatternTo(int to);
  void setLength(int length);
  void setStepTicks(int direction);

  // ---- Pads and transport ----
  void padOn(int track, uint8_t velocity = 110);
  void padOff(int track);
  void togglePlay();
  void queuePattern(int pattern);
  void tap();
  bool recording() const { return recording_; }
  void setRecording(bool on) { recording_ = on; }
  void toggleMute(int track);
  void toggleSolo(int track);

  // ---- Samples ----
  void assignSample(const char* path, uint16_t rate, ui::App& app) override;
  const char* targetName() const override;
  // The selected track's sample name, or "-".
  void sampleName(int track, char* out, int size) const;
  SampleRef sampleOf(int track) const;
  // Loading the project's samples into the pool, or -1 when nothing's loading.
  float loadProgress() const;
  // Crops the selected track's sample to its Start and End: a new WAV on the card, loaded
  // and put on the track, with Start and End reset. False, with error(), if it can't start.
  bool crop();
  bool cropping() const { return cropTrack_ >= 0; }
  // Something to tell the user once a job finishes, or "". Clears it.
  const char* takeNotice();

  // ---- Files ----
  bool save(const char* name);
  bool load(const char* name);
  void newProject();
  const char* name() const { return name_; }
  // The last thing that went wrong, for a toast.
  const char* error() const { return error_; }

 private:
  void resolveSamples();
  bool saveTo(const char* name);
  bool loadFrom(const char* name, bool working);

  Backend& backend_;
  int track_ = 0;
  bool recording_ = false;
  bool dirty_ = false;
  uint32_t changedAt_ = 0;
  uint32_t now_ = 0;
  bool loadingSlots_ = false;
  bool resolveAfterJob_ = false;
  char name_[kProjectNameLength] = "";
  char error_[40] = "";
  char notice_[40] = "";
  char noticeOut_[40] = "";
  int cropTrack_ = -1;
  uint16_t cropRate_ = kSampleRate;
  void finishCrop(const JobStatus& job);
  seq::TapTempo tap_;
};

}  // namespace sistra
