# CC modulation

Each sequencer track has 4 modulators. Each one sends an LFO, an envelope or the board's
motion to one CC. LFO mode, in `docs/ui.md`, puts 16 of them on screen to drive external
gear. In Sequencer mode, Enter on the Track page's Modulators row edits the selected
track's four. They're `Track::mods` in `firmware/components/seq/include/seq/project.h`.

## Settings on every modulator

| Setting | What it does |
|---|---|
| Source | Off, LFO, envelope or motion |
| CC | The controller number to send |
| Polarity | **Unipolar** moves from low to high. **Bipolar** swings either side of a centre by a depth |
| Low, high | Unipolar: the CC range it moves over. Set low above high to invert it |
| Centre, depth | Bipolar: the value it swings around, and how far either side. Past 0 or 127 it flattens; a negative depth inverts it |
| Channel | The track's channel by default, or any other, to reach gear the track doesn't play |

## LFO

| Setting | What it does |
|---|---|
| Shape | Sine, triangle, ramp, saw, square, sample and hold, smooth random |
| Period | Length of a cycle in ticks, at 96 per quarter note |
| Phase | Where in the cycle it starts, as a percent |
| Retrigger | Restart on each note, instead of staying locked to the transport |

Without retrigger, an LFO starts its cycle when the transport starts, so a 1-bar LFO stays
lined up with the bar. LFOs only run while the transport is playing.

## Envelope

| Setting | What it does |
|---|---|
| Attack, decay, release | Stage lengths in ticks, so they follow the tempo |
| Sustain | The level it holds, as a percent of the way from low to high |
| Trigger | **Note:** every note, with a chord counting once. **Legato:** only a note that starts while the track is silent. **Pattern:** each pass of the pattern, with no notes needed. **Shake:** each shake of the board, playing or not |
| One shot | Run through decay and release however short the notes are. Pattern and Shake triggers always do this |

- Stages are straight lines in CC values.
- Echoes and ratchets are real notes, so they trigger it too, when they sound.
- A retrigger rises from the current level, so the CC doesn't jump.
- The first CC value goes out just before the note that triggered it.
- Envelopes also respond to live notes while stopped. On an external clock they only move
  while clock messages are arriving.

## Motion

| Setting | What it does |
|---|---|
| Moved by | **Tilt X:** low with the left edge tipped down, high with the right. **Tilt Y:** low tipped towards you, high away. **Shake:** low when still, jumping up with a shake and dying away over about 0.3s |

Level is the middle of the range, and tilt reaches the ends at 40 degrees (see "IMU" in
`docs/hardware.md`). Motion runs whether the transport is playing or not, and a value goes
out only when it changes, so a board held still sends nothing after the first. It counts
toward the output limit like any other modulator. Without an IMU it sits at the middle
(tilt) or the bottom (shake).

## Behaviour to know about

- **Stop:** a running envelope goes straight to its low value. An LFO stays at its last value.
- **Mute:** a muted track sends no CCs from its modulators, and a running envelope goes to
  its low value. A track that isn't soloed while another is behaves the same.
- **Solo:** in LFO mode, while any slot is soloed only soloed slots send; the others behave
  as muted. Switching polarity keeps the sweep, so a bipolar envelope's low value is the
  centre minus the depth.
- **Power on:** an envelope that hasn't been triggered sends nothing, so it can't move
  anything on the receiving gear.
- **Same CC twice:** nothing stops two modulators sending the same CC on the same channel.
  They'd fight.

## Output limit

Modulators update every 2 ticks, and together send at most 4 CCs per update. That's about
384 CCs per second at 120 BPM, and a DIN cable carries about 1000 messages per second. Writes
to DIN block the sequencer task and USB drops packets when its buffer is full, so without a
limit heavy modulation could delay clock or lose note-offs. Modulators take turns when the
limit is reached, so none of them stalls. The first value of an envelope or a retriggered
LFO goes out straight away and doesn't count toward the limit.

`Sequencer::setCcPerUpdate` changes the limit. The System page's Fast CC rate sets it to 8,
for USB without DIN, in the Sequencer and in LFO mode.

Neither figure has been tested on hardware yet. Bring-up should check them with several
modulators running on a real synth.
