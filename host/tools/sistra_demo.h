#pragma once
// A project to look at: the made-up card's drums and textures on seven tracks, with
// steps, locks and a held pad, for Sistra Cardputer's renders and UI tests.
#include "fake_sistra.h"
#include "sistra/studio.h"

inline void fillDemo(FakeSistra& fake, sistra::Studio& studio) {
  fillCard(fake);
  sistra::Project& p = fake.project();
  const char* paths[] = {"drums/kick deep.wav", "drums/snare brush.wav", "drums/hat closed.wav",
                         "drums/hat open.wav",  "drums/rim.wav",         "textures/harbour rain.wav",
                         "textures/bowed glass.wav"};
  for (int t = 0; t < 7; ++t) {
    // The rain at 16kHz and the glass as ADPCM, so every way of keeping a sample is in use.
    const uint16_t rate = t == 5 ? 16000 : t == 6 ? 32000 | sistra::kAdpcmBit : 32000;
    p.tracks[t].sound.sample = static_cast<uint8_t>(p.slotFor(paths[t], rate));
  }
  p.bpmHundredths = 9200;
  p.swing = 56;
  p.tracks[2].sound.choke = 1;
  p.tracks[3].sound.choke = 1;
  sistra::Sound& rain = p.tracks[5].sound;
  rain.loopMode = sistra::LoopMode::PingPong;
  rain.start = 6000;
  rain.end = 52000;
  rain.loop = 30000;
  rain.attack = 90;
  rain.release = 100;
  rain.filter = sistra::FilterType::LowPass;
  rain.cutoff = 70;
  rain.reverbSend = 90;
  rain.oneShot = false;
  p.tracks[6].sound.reverse = true;
  p.tracks[6].sound.pitch = -5;
  p.tracks[1].sound.reverbSend = 30;
  p.tracks[4].muted = true;
  auto hit = [&](int track, int step) { return p.steps.findOrCreate(0, track, step); };
  for (int s : {0, 7, 10}) hit(0, s);
  for (int s : {4, 12}) hit(1, s);
  hit(1, 15)->velocity = 45;
  p.locks.set(0, 1, 15, sistra::Param::Pitch, 64 + 5);
  for (int s = 0; s < 16; s += 2) hit(2, s)->velocity = s % 4 ? 60 : 100;
  hit(2, 13)->ratchet = 3;
  hit(3, 14);
  for (int s : {3, 9}) hit(4, s);
  hit(5, 0)->gate = 31 * sistra::kGateUnit;  // near the longest a gate can be
  p.lengths[0][5] = 32;
  hit(6, 8);
  p.locks.set(0, 6, 8, sistra::Param::Cutoff, 40);
  p.lengths[0][6] = 12;
  p.lengths[0][2] = 15;
  std::snprintf(p.name, sizeof(p.name), "harbour");
  fake.startLoadSlots(p.samples, sistra::kProjectSamples);
  studio.tick(1000);
}
