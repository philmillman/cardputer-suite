#include "synth/guitar_input.h"

namespace synth {

using midi::Event;

void GuitarInput::configure(const GuitarConfig& config) {
  config_ = config;
  for (int ch = 0; ch < 16; ++ch) {
    lastSeenMs_[ch] = kNeverSeen;
    bendRange_[ch] = config.bendRangeSemis;
    rpnMsb_[ch] = 127;
    rpnLsb_[ch] = 127;
    lastBend_[ch] = 0;
  }
  for (Pending& p : pending_) p.used = false;
}

bool GuitarInput::monoActive() const {
  if (config_.mode != PickupMode::Auto) return config_.mode == PickupMode::Mono;
  int recent = 0;
  for (float seen : lastSeenMs_) {
    if (seen >= 0.0f && nowMs_ - seen <= kAutoWindowMs) ++recent;
  }
  return recent >= 2;
}

int GuitarInput::stringFor(uint8_t channel) const {
  const int offset = (channel - config_.baseChannel) & 15;
  const int string = offset % kVoices;
  return config_.reverseStrings ? kVoices - 1 - string : string;
}

void GuitarInput::play(uint8_t channel, uint8_t note, uint8_t velocity) {
  if (monoActive()) {
    synth_.noteOnString(stringFor(channel), channel, note, velocity);
  } else {
    synth_.noteOnPoly(channel, note, velocity, stringFor(channel));
  }
}

void GuitarInput::onNoteOn(const Event& e) {
  const uint8_t ch = e.channel();
  if (e.d2 <= config_.velocityGate) {
    ++monitor_.rejected;
    return;
  }
  lastSeenMs_[ch] = nowMs_;
  monitor_.monoDetected = monoActive();
  ++monitor_.noteOns[ch];
  monitor_.lastNote[ch] = e.d1;

  if (config_.holdoffMs == 0) {
    play(ch, e.d1, e.d2);
    return;
  }

  // On one string a new note replaces the one still being held back. That's
  // the usual shape of a glitch: a wrong pitch for a few ms, then the right one.
  Pending* slot = nullptr;
  for (Pending& p : pending_) {
    if (p.used && monoActive() && p.channel == ch) {
      ++monitor_.rejected;
      slot = &p;
      break;
    }
  }
  if (!slot) {
    for (Pending& p : pending_) {
      if (!p.used) {
        slot = &p;
        break;
      }
    }
  }
  if (!slot) {
    // Every slot is waiting. Never lose a note: play it straight away.
    play(ch, e.d1, e.d2);
    return;
  }
  *slot = {true, ch, e.d1, e.d2, 0.0f};
}

void GuitarInput::onNoteOff(const Event& e) {
  const uint8_t ch = e.channel();
  for (Pending& p : pending_) {
    if (p.used && p.channel == ch && p.note == e.d1) {
      p.used = false;
      ++monitor_.rejected;
      return;
    }
  }
  synth_.noteOff(ch, e.d1);
}

void GuitarInput::onCc(const Event& e) {
  const uint8_t ch = e.channel();
  switch (e.d1) {
    case midi::kCcModWheel:
      synth_.setModWheel(static_cast<float>(e.d2) / 127.0f);
      break;
    case midi::kCcBrightness:
      synth_.setBrightness((static_cast<float>(e.d2) - 64.0f) / 64.0f * 3.0f);
      break;
    case midi::kCcSustain:
      synth_.sustain(ch, e.d2 >= 64);
      break;
    case midi::kCcRpnMsb:
      rpnMsb_[ch] = e.d2;
      break;
    case midi::kCcRpnLsb:
      rpnLsb_[ch] = e.d2;
      break;
    case midi::kCcDataEntryMsb:
      if (rpnMsb_[ch] == 0 && rpnLsb_[ch] == 0 && e.d2 > 0) {
        bendRange_[ch] = static_cast<float>(e.d2);
        synth_.bend(ch, static_cast<float>(lastBend_[ch]) / 8192.0f * bendRange_[ch]);
      }
      break;
    case midi::kCcAllSoundOff:
    case midi::kCcAllNotesOff:
      for (Pending& p : pending_) p.used = false;
      synth_.allNotesOff();
      break;
    default:
      break;
  }
}

void GuitarInput::onBend(const Event& e) {
  const uint8_t ch = e.channel();
  lastBend_[ch] = e.bendValue();
  monitor_.lastBend[ch] = static_cast<int16_t>(lastBend_[ch]);
  synth_.bend(ch, static_cast<float>(lastBend_[ch]) / 8192.0f * bendRange_[ch]);
}

void GuitarInput::handle(const Event& e) {
  if (e.isNoteOn()) {
    onNoteOn(e);
  } else if (e.isNoteOff()) {
    onNoteOff(e);
  } else if (e.type() == midi::kControlChange) {
    onCc(e);
  } else if (e.type() == midi::kPitchBend) {
    onBend(e);
  } else if (e.type() == midi::kChannelPressure) {
    synth_.setPressure(e.channel(), static_cast<float>(e.d1) / 127.0f);
  }
}

void GuitarInput::advance(float milliseconds) {
  nowMs_ += milliseconds;
  if (config_.holdoffMs == 0) return;
  const float limit = static_cast<float>(config_.holdoffMs);
  for (Pending& p : pending_) {
    if (!p.used) continue;
    p.ageMs += milliseconds;
    if (p.ageMs >= limit) {
      p.used = false;
      play(p.channel, p.note, p.velocity);
    }
  }
}

}  // namespace synth
