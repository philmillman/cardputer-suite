#pragma once
#include <cstdint>

#include "midi/event.h"
#include "seq/project.h"
#include "seq/tap_tempo.h"

namespace seq {

enum class ClockSource : uint8_t { Internal, External };

// Pure sequencing logic: no hardware, no heap, no blocking. The device calls
// advanceMicros() from a high-priority timer task and hands incoming MIDI to
// handleMidi() on that same task.
class Sequencer {
 public:
  static constexpr int kSchedulerSize = 384;
  static constexpr int kArpHeld = 12;
  static constexpr int kLiveNotes = 12;
  static constexpr int kMaxOutputPerNote = 4;

  Sequencer(Project& project, midi::Sink& out);

  void start();
  void stop();
  void resume();
  bool playing() const { return playing_; }

  void setClockSource(ClockSource source);
  ClockSource clockSource() const { return clockSource_; }
  void advanceMicros(uint32_t micros);
  void handleMidi(const midi::Event& e);
  // Returns the new tempo in hundredths of a BPM once there are enough taps.
  uint32_t tapTempo(uint64_t nowMicros);

  // Switches at the next pattern boundary, or immediately if stopped.
  void queuePattern(uint8_t pattern);
  void setChainMode(bool on) { chainMode_ = on; }
  uint8_t currentPattern() const { return pattern_; }
  // The pattern waiting for the next boundary, or -1.
  int queuedPattern() const { return queuedPattern_; }

  void setLiveTrack(uint8_t track) { liveTrack_ = track; }
  uint8_t liveTrack() const { return liveTrack_; }
  void liveNoteOn(uint8_t note, uint8_t velocity);
  void liveNoteOff(uint8_t note);

  void setRandomSeed(uint32_t seed) { rng_ = seed ? seed : 1; }

  // For driving modulators without playing notes, as LFO mode does: a note starting or
  // ending as far as a track's envelopes are concerned.
  void gateOn(uint8_t track) { noteStarted(track); }
  void gateOff(uint8_t track) { noteEnded(track); }
  // The CC value a modulator last sent, or -1.
  int modValue(uint8_t track, uint8_t mod) const { return mods_[track][mod].lastValue; }
  // Forgets where every modulator was: envelopes go idle and the next values are sent even
  // if they're the ones sent last. For a project swapped in while running.
  void resetMods();
  // The board's motion, for Motion modulators and Shake envelopes: tilt -1..1, shake 0..1,
  // and a count that goes up with each shake.
  void setMotion(float tiltX, float tiltY, float shake, uint32_t shakes) {
    tiltX_ = tiltX;
    tiltY_ = tiltY;
    shake_ = shake;
    shakes_ = shakes;
  }
  // How many modulator CCs may go out per update, every 2 ticks. 4 keeps a DIN cable
  // well clear of full at 120 BPM; USB alone can take more.
  void setCcPerUpdate(int count) { ccPerUpdate_ = count < 1 ? 1 : count; }

  // For the UI.
  int stepPosition(uint8_t track) const;
  // Ticks since the track's step 0 on this pass through the pattern, for recording.
  uint32_t trackTick(uint8_t track) const { return trackTick_[track]; }
  uint32_t droppedNotes() const { return dropped_; }

 private:
  struct Scheduled {
    uint32_t tick;
    midi::Event event;
    uint8_t track;
  };
  struct ArpState {
    uint8_t held[kArpHeld];
    uint8_t count;
    uint8_t velocity;
    bool live;
    uint32_t untilTick;
    uint32_t nextTick;
    int position;
  };
  struct LiveNote {
    bool used;
    uint8_t input;
    uint8_t channel;
    uint8_t track;
    uint8_t count;
    uint8_t outputs[kMaxOutputPerNote];
    int8_t arpTrack;
  };
  enum class EnvStage : uint8_t { Idle, Attack, Decay, Sustain, Release };
  struct ModState {
    int16_t lastValue;
    uint8_t randomA;
    uint8_t randomB;
    uint32_t lastCycle;
    uint32_t lfoOrigin;
    EnvStage stage;
    uint32_t stageStart;
    float startLevel;
    float level;
  };

  void tick();
  void runDueEvents();
  void firePatternSteps();
  // `delay` ticks from now, for swing.
  void fireStep(uint8_t trackIndex, uint8_t stepIndex, uint32_t delay);
  bool anyModSolo() const;
  void runArps();
  void runMods();
  void triggerPatternEnvelopes();
  void triggerShakeEnvelopes();
  float motionLevel(const MotionConfig& motion) const;
  void noteStarted(uint8_t trackIndex);
  void noteEnded(uint8_t trackIndex);
  void triggerEnvelope(uint8_t trackIndex, uint8_t modIndex);
  void parkEnvelope(uint8_t trackIndex, uint8_t modIndex);
  void advanceEnvelope(const EnvConfig& env, ModState& state) const;
  float lfoLevel(const LfoConfig& lfo, ModState& state);
  bool sendModValue(uint8_t trackIndex, uint8_t modIndex, float level);
  void checkPatternBoundary();
  void switchPattern(uint8_t pattern);

  void emitNote(uint8_t trackIndex, uint8_t note, uint8_t velocity, uint32_t atTick,
                uint32_t lengthTicks);
  int transformNote(const FxConfig& fx, uint8_t note, uint8_t* out) const;
  uint8_t transformVelocity(const FxConfig& fx, uint8_t velocity);
  bool schedulePair(uint8_t trackIndex, uint8_t note, uint8_t velocity, uint32_t atTick,
                    uint32_t lengthTicks);
  void sendNoteOn(uint8_t channel, uint8_t note, uint8_t velocity);
  void sendNoteOff(uint8_t channel, uint8_t note);
  void allSoundingOff();
  uint32_t nextRandom();
  int arpLength(const ArpState& arp, const ArpConfig& config) const;
  uint8_t arpNote(ArpState& arp, const ArpConfig& config);

  Project& project_;
  midi::Sink& out_;
  ClockSource clockSource_ = ClockSource::Internal;
  bool playing_ = false;
  bool chainMode_ = false;
  uint8_t pattern_ = 0;
  int16_t queuedPattern_ = -1;
  uint8_t chainIndex_ = 0;
  uint8_t chainRepeat_ = 0;
  uint8_t liveTrack_ = 0;

  uint32_t now_ = 0;             // free-running, drives notes and arps
  uint32_t patternTick_ = 0;
  uint32_t transportTick_ = 0;   // since start, so synced LFOs line up with the bars
  uint32_t trackTick_[kTracks] = {};
  uint32_t clockDivider_ = 0;
  uint32_t modDivider_ = 0;
  uint64_t tickAccumulator_ = 0;

  Scheduled scheduled_[kSchedulerSize];
  int scheduledCount_ = 0;
  uint32_t dropped_ = 0;
  uint8_t sounding_[16][128];
  ArpState arps_[kTracks];
  LiveNote live_[kLiveNotes];
  ModState mods_[kTracks][kCcMods];
  uint16_t trackNotes_[kTracks] = {};  // notes sounding, which is an envelope's gate
  int nextMod_ = 0;
  int ccPerUpdate_ = 4;
  float tiltX_ = 0.0f;
  float tiltY_ = 0.0f;
  float shake_ = 0.0f;
  uint32_t shakes_ = 0;
  uint32_t shakesSeen_ = 0;
  bool shakesKnown_ = false;
  uint32_t rng_ = 0x1234567u;

  TapTempo tap_;
};

}  // namespace seq
