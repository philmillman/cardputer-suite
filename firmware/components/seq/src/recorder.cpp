#include "seq/recorder.h"

#include <algorithm>

namespace seq {

uint8_t Recorder::stepFor(const Project& project, uint8_t pattern, uint8_t track,
                          uint32_t trackTick) {
  const uint32_t stepTicks = std::max<uint8_t>(project.tracks[track].stepTicks, 1);
  const uint32_t length = std::max<uint8_t>(project.lengths[pattern][track], 1);
  // Nearest step: a note played just before the beat belongs on the beat.
  return static_cast<uint8_t>(((trackTick + stepTicks / 2) / stepTicks) % length);
}

void Recorder::noteOn(Project& project, uint8_t pattern, uint8_t track, uint32_t trackTick,
                      uint8_t note, uint8_t velocity) {
  const uint8_t step = stepFor(project, pattern, track, trackTick);
  const bool wasEmpty = project.steps.find(pattern, track, step) == nullptr;
  if (!project.addNote(pattern, track, step, note)) return;
  Step* s = project.steps.find(pattern, track, step);
  // A chord takes the loudest of its notes.
  s->velocity = wasEmpty ? velocity : std::max(s->velocity, velocity);

  noteOff(project, note, trackTick);  // a repeat of a held note starts again
  for (Held& h : held_) {
    if (h.used) continue;
    h = {true, note, pattern, track, step, trackTick};
    return;
  }
}

void Recorder::noteOff(Project& project, uint8_t note, uint32_t trackTick) {
  for (Held& h : held_) {
    if (!h.used || h.note != note) continue;
    h.used = false;
    Step* s = project.steps.find(h.pattern, h.track, h.step);
    if (!s) return;
    const uint32_t stepTicks = std::max<uint8_t>(project.tracks[h.track].stepTicks, 1);
    const uint32_t heldTicks = trackTick - h.startTick;
    const uint32_t gate = heldTicks * 100 / stepTicks;
    s->gate = static_cast<uint8_t>(std::clamp<uint32_t>(gate, kMinGate, kMaxGate));
    return;
  }
}

void Recorder::reset() {
  for (Held& h : held_) h.used = false;
}

}  // namespace seq
