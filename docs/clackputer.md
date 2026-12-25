# Clackputer

![Clackputer's start-up: an upside-down anchor presses down like a key and springs back](images/clackputer-splash.gif)

A percussion instrument for the Cardputer-ADV, made of recorded keys, buttons, knobs and
latches. The keyboard is 26 pads, and what's played on them goes into eight loops that
build up as they go round. Each loop has its own effects, and there are more on the whole
mix. It sends and follows MIDI clock and plays from and sends notes, over USB.

It's a firmware of its own, built from the same drivers and UI as Bay Mud. The user's
manual is [clackputer-manual.pdf](clackputer-manual.pdf); this page is how it works.

## Its look

The nautical artifacts theme: greys only, on near-black, with hairline rules and square
corners. It's a `ui::Theme` (`components/clack/src/theme.cpp`), as Sistra Cardputer's
colours are, so the lists, dialogs and System page are the shared ones. The theme has no
colour to signal with, so anything another firmware says in red or green is said in words,
brightness or blinking: a loop recording has a thick blinking ring and says `rec`.

The eight rings on the Loops page are its one drawing of its own. Each ring's edge is
worked out once and shaded between the greys, which the 8-bit canvas has a run of.

## Building and flashing

```bash
pio run -e clack -t upload
```

| Build | What it is |
|---|---|
| `clack` | Clackputer, with USB MIDI plus a serial port for logs |
| `clack-release` | The same with USB MIDI only |
| `clack-bench` | Measures the engine and the looper at start-up and logs it, then logs its load, dropouts and memory as it's played |

Or the web flasher (`web/`), where Clackputer is a choice of its own.

**Flashing it replaces Bay Mud and Workshop Cardputer, or Sistra Cardputer and its sample
pool.** Bay Mud's presets and projects stay: the `storage` partition is in the same place
in both tables, and each firmware leaves the other's files alone. Settings in NVS are kept
in their own namespace (`clack`), and the SD card isn't used.

## Flash layout

`firmware/partitions_clackputer.csv`:

| Name | Offset | Size | What it holds |
|---|---|---|---|
| nvs | 0x9000 | 16KB | Settings: volume, brightness, the splash's wait |
| otadata | 0xd000 | 8KB | Kept so the tools treat this table like the others; never read |
| phy_init | 0xf000 | 4KB | |
| factory | 0x10000 | 4MB | The firmware and the sounds, about 3MB |
| storage | 0x410000 | 2MB | LittleFS: the songs |

## The sounds

They're Josh Comeau's [button-sounds](https://github.com/joshwcomeau/button-sounds), 55
recordings under the MIT licence, each with 4 to 8 takes of a press and of its release.
`host/tools/make_clack_samples.py` fetches them at a fixed commit, cuts out the takes,
trims and fades them, and writes `components/clack/assets/samples.bin`: 16-bit mono at
32kHz with an index. The firmware embeds it and plays it straight from flash.

A kit (`components/clack/src/kits.cpp`) is a table of 26 sounds with a tuning each. Each hit
picks one of its sound's takes, never the same one twice running. `make clack-kits` in `host/` renders every kit to a
WAV.

## Loops

`components/clack/src/looper.cpp`:

- **Hits, not audio.** A loop is a list of hits: where, which pad, how hard, how long the
  key was held, and which pass it was played on. All eight share 2048. So a loop follows
  the tempo, changes kit, and plays at half speed or backward without sounding stretched.
- **Time** is counted in ticks, 960 to a beat, with a fraction below that, so loops of
  unrelated lengths stay where they should be over hours.
- **The first loop** records with no tempo. Closing it reads its length as a power of two
  of beats, whichever is from 80 to 160 BPM, and places its hits again in ticks.
- **Later loops** are fitted to half, one, two or four times the first, by whichever ratio
  is nearest, and are lined up with it. A free loop keeps its own length.
- **Quantize** moves a hit as it's recorded. One moved later than it was played has been
  heard already, so it's marked to be skipped once.
- **Undo** takes off the hits of the newest pass. Each time round while overdubbing is a
  pass. A cleared loop's hits stay until something else is recorded there.
- **MIDI clock** arrives up to a millisecond or so early or late, so the looper predicts
  when each is due and corrects its time and tempo by a small part of the miss. The loops
  follow that, and close what drift is left over a few clocks rather than jumping.

## The sound

`voice.cpp`, `engine.cpp` and `effects.cpp`:

- **24 voices** into a bus for each loop, then the mix. A 25th hit takes the oldest
  voice, which fades out.
- **A loop's bus:** drive and grit (Bay Mud's, `synth/drive.h`), a state-variable filter, a
  resonator and its volume. The resonator is a tuned comb, C2 upwards, that rings like a
  string at each hit. A bus with nothing playing or ringing is skipped.
- **Echo and reverb** are Sistra Cardputer's (`sistra/effects.h`), fed by a send from each
  bus.
- **The master:** drive, grit, one sweep filter that goes both ways, the punch-ins, and the
  volume. The punch-ins play back the last 0.75 seconds of the mix.

## Playing in time

The screen takes milliseconds to draw, so the keys don't wait for it. A task of their own
on core 0 reads the keyboard every millisecond and hands what's played to the audio task
with the time it happened. The audio task, alone on core 1, plays it in the next 64-frame
block (2ms) and records it where it was played, allowing for the output's own delay. Keys
that change pages and settings go on to the UI task.

On the board, 24 voices with every effect on take 48% of a block on average and 55% at most,
and the looper with all 2048 hits up to 31%. Each block it passes over the hits nowhere near
their time with one comparison in whole ticks. The voices, engine, effects and looper run
from IRAM, as the sounds stream through the flash cache.

Only the audio task touches the looper and the engine. Settings are atomics that it reads
when they change, and everything else reaches it through queues.

## Saving

Songs are files in LittleFS, sixteen places and the working copy.
Every field is checked before anything changes. Writing flash stalls both cores, the audio
with them, so nothing is saved while music plays: the working copy waits until it has
stopped and nothing has been played for three seconds, and saving to a place asks to stop
first.

## MIDI

Notes 36 to 61 are the pads from the bottom row's left to the top row's right, in and out.
Notes out go on each loop's own channel, 1 to 8, with pitched hits as their pitch around
note 60. Clock out has a start and stop with it, and is off while following clock in.

## On a desktop

| Command | What it does |
|---|---|
| `make sim-clack` | Runs it in a window |
| `make clack-kits` | Every kit as a WAV, in `host/out/` |
| `make render` | A demo song among the others, `host/out/clack_demo.wav` |
