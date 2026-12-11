# Sistra Cardputer

![Sistra Cardputer's start-up: Sistra's logo, with rings rippling out](images/sistra-splash.gif)

A 16-track sampler and step sequencer for the Cardputer-ADV, made for
[Sistra](https://sistra.bandcamp.com/). It plays drum hits as tightly as it plays long
loops, pads and drones. Samples come from the SD card or the built-in mic, and play from
a pool in the board's flash. A step sequencer with per-step locks plays them, along with a
delay and a reverb. It follows MIDI clock and plays from MIDI notes over USB.

It's a firmware of its own, built from the same drivers and UI as Bay Mud. The user's
manual is [sistra-manual.pdf](sistra-manual.pdf); this page is how it works.

## Its look

Sistra Cardputer draws in the colours of Sistra's records: the logo's mint, coral pink,
periwinkle and violet, and a little orange, on black, with panels of the covers' darkest
indigo. A purple background washed the screen out. The UI's screens only name
roles (background, panel, text, accent and so on), and `ui::Theme`
(`components/ui/include/ui/theme.h`) gives each role a colour. Sistra passes its own
(`components/sistra/src/theme.cpp`) before building the display's palette; Bay Mud and
Workshop Cardputer keep the default. The splash is Sistra's logo from its records, a mint
disc with SI / ST / RA, with rings rippling out like the line patterns on the covers. Its
manual and its pages on the web flasher use the same colours.

## Building and flashing

```bash
pio run -e sistra -t upload
```

| Build | What it is |
|---|---|
| `sistra` | Sistra Cardputer, with USB MIDI plus a serial port for logs |
| `sistra-release` | The same with USB MIDI only |

Or the web flasher (`web/`), where Sistra Cardputer is a choice of its own.

**Flashing it replaces Bay Mud and Workshop Cardputer.** It has its own flash layout, so
neither of them, nor Bay Mud's presets and projects in flash, survive it. Flashing either
of them back writes their layout again, and Bay Mud's storage starts empty. Settings in
NVS are kept in their own namespaces (`sistra`, `baymud`, `cards`), and the SD card isn't
touched.

To flash, press Fn+b on a running board, or hold G0 while plugging in USB, as for Bay
Mud.

## Flash layout

`firmware/partitions_sistra.csv`:

| Name | Offset | Size | What it holds |
|---|---|---|---|
| nvs | 0x9000 | 16KB | Settings: volume, brightness, the splash's wait |
| otadata | 0xd000 | 8KB | Kept so the tools treat this table like the others; never read |
| phy_init | 0xf000 | 4KB | |
| factory | 0x10000 | 1.25MB | The firmware, about 670KB |
| samples | 0x150000 | 6.7MB | The sample pool |

There's no LittleFS. Projects live on the SD card.

The single image for M5Burner and Launcher (`sistra-cardputer-<version>.bin`) has a table of
its own, made by `single_files()` in `web/build.py`: the firmware's slot only as big as the
firmware, and `samples` as a SPIFFS partition, the kind Launcher makes, taking the rest of
the flash Launcher leaves free. That's a pool of about 97 seconds, less as the firmware
grows. The firmware finds `samples` by its label, so either table works.

## The sample pool

Samples play straight from flash. The `samples` partition is memory-mapped whole at
start-up, so a voice reads a sample as if it were in RAM. 16-bit mono at 32kHz fills
about 64KB a second, so the pool holds about 109 seconds of sound. A sample loaded at
24kHz takes three quarters of the room, for 145 seconds, at the cost of everything over
12kHz; at 16kHz, half, for 218 seconds, at the cost of everything over 8kHz. The Samples
page's `q` picks how new loads are kept: 32kHz, then 24kHz, then 16kHz, then ADPCM. A
voice plays any of them at the codec's 32kHz, stepping through the sample at its rate over
32000 (`components/sistra/src/voice.cpp`). `kPoolRates` in `sistra/audio.h` lists the
four, and the pool's directory and project files accept only those.

ADPCM keeps a sample at 32kHz in IMA ADPCM, 4 bits a frame, for about 420 seconds of
pool. The price is hiss: on the demo's samples the noise is 50dB under a bell, 38dB under
a slow texture, and about 23dB under hi-hats and a plucked kantele (`make adpcm` in `host`
renders the demo both ways to listen to). So it's for long, tonal sounds that would fill
the pool, not the default. The pool and projects keep it as a rate with `kAdpcmBit` set
(32000 | 0x8000), so everything that matches a file to its copy treats it as one more
rate, and older pools and projects load as they were; `poolHz()` gives the rate in Hz.
`components/sistra/src/adpcm.cpp` codes a sample in 256-frame blocks of 132 bytes: the
first frame as is, the step index to start from, then 255 nibbles, so playback can
start in any block. The pool codes a block at a time as the importer adds frames, trying
the 17 step indices nearest the last block's end for each block's start (within 0.1dB of
trying all 89; a look-ahead encoder tried in `host/tools/ima_adpcm.h` gained only about
1dB for 35 times the work). A voice reads an ADPCM sample through a window of one decoded
block, 514 bytes of its own, plus the next block's first frame from its header, so the
two frames it reads between are always there; leaving the window, either way, decodes
the block it enters. The waveform and Crop read through `FrameReader` and `readFrames()`.

`components/sistra/src/pool.cpp` lays it out:

- **A directory**, kept twice, 16KB each, at the start. Each entry is 64 bytes: the
  sample's name and where it came from (a hash of its path under `/samples`, its size and
  modification time), its rate, length, peak and where it sits. Up to 128 samples. A new
  directory goes in the older copy, header last. A write cut short by power loss leaves
  the other copy, which is read instead.
- **The samples**, from 32KB on, each starting on a 4KB sector.

New samples go in a ring: each after the last one written, wrapping round to the start.
The oldest samples in its way are pushed out, except those the current project uses.
Every sector is written about as often as every other. A pool that's full of samples
in use refuses a new one rather than losing any.

### Wear

Playing doesn't wear flash: it only reads. Only loading wears it, and only for samples
that aren't already in the pool. Each sector of the S3's NOR flash is good for about
100,000 erases. Filling the whole pool ten times a day would take decades to wear it out,
and the ring spreads what wear there is evenly. The desktop tests check that no sector is
worn much more than the average.

### Writing it

Erasing and writing flash stalls the cache, and with it every task running from flash,
the audio task included. So the worker task asks the audio task to stop first:

1. The audio task fades every voice for a block, then stops them all, since nothing may
   read the pool while it changes.
2. The audio task outputs silence. The sequencer's timeline waits, and picks up where it
   was afterwards.
3. The worker erases and writes, then lets the audio go.

Loading a sample therefore mutes the board for as long as it takes, about a second for a
second of sound from the SD card. The underrun count is reset afterwards, since that
silence was on purpose.

### Loading

`components/sistra/src/wav.cpp` reads any common WAV:

- 8, 16, 24 or 32-bit integer, or 32-bit float.
- `WAVE_FORMAT_EXTENSIBLE`.
- Any number of channels, which are averaged to mono.
- Any rate from 4kHz to 192kHz.
- Chunks in any order.

The rate is converted by linear interpolation, low-passed first by a 4th-order
Butterworth at 45% of the new rate when going down, so nothing aliases. A sample can be
up to 60 seconds long.

## The SD card

| Path | What's there |
|---|---|
| `/samples` | WAVs, in folders as you like. Projects name samples by their path under it |
| `/samples/rec` | Recordings: `rec-001.wav`, `rec-002.wav` and on |
| `/sistra/projects` | Saved projects, `name.sis` |
| `/sistra/working.sis` | The working copy, saved three seconds after each change and opened at start-up |
| `/samples/demo`, `/sistra/projects/demo.sis` | The demo, from the SD card page: eight samples cut from public domain recordings, and a project that plays them (`demos/` in this repo) |

The SD card page at [cardputer.philmill.dev/sd](https://cardputer.philmill.dev/sd/)
(`web/src/sd/`) converts sound files, or whole folders of them in their own layout, into
`/samples` from a card reader. The browser
decodes them (WAV, AIFF, FLAC, MP3, OGG, M4A) and resamples them with its own sinc
resampler to 32kHz, 24kHz or 16kHz; the page averages the channels to mono, as the board
does, and writes 16-bit with triangular dither and the same 44-byte header as recordings.
Loaded with the Samples page at the same rate, they go into the pool with no conversion;
at another rate the board resamples them again. Its ADPCM choice writes 32kHz WAVs too,
and counts the pool as ADPCM keeps them; the board codes them as the Samples page loads
them at ADP. It can also trim silence, normalise, and cut to
60 seconds, and keeps each path under `/samples` within a project's 63 characters.

A project is a few hundred bytes. Only the steps and locks in use are written, magic
`SIST`, and every field is checked before anything is changed. Opening a project loads
whatever of its samples the pool doesn't have, or has an older copy of. A sample whose
file is gone from the card still plays if the pool has it.

## The sound

`components/sistra/src/voice.cpp`, `engine.cpp`, `effects.cpp`:

- **24 voices.** Each has a sample, start and end, forward or reverse, pitch by linear
  interpolation, forward or ping-pong loops, an envelope (attack, decay, sustain,
  release), a state-variable filter (low-pass, high-pass or band-pass with resonance) and
  sends to the delay and reverb.
- **One-shot or gated.** A one-shot sound plays to its end whatever the gate; a looping
  one always follows its gate.
- **Exact timing.** A note can start, release or fade at any frame of a 64-frame block, so
  the sequencer puts every hit on the frame it belongs to.
- **No clicks.** A retriggered or choked note fades over 64 frames (2ms) while the new one
  starts. A note started part-way into a sample ramps in over 16 frames, and the last 32
  frames of a one-shot fade.
- **Choke groups and voices per track.** A track in a choke group (1 to 4) cuts off the
  others in it, like an open and closed hat. A track plays one note at a time, or up to
  four.
- **Sends.** The delay keeps 16-bit samples, 0.75 seconds (48KB), with a tone filter on
  its repeats, and its time follows the tempo. The reverb is Freeverb's four combs and two
  allpasses with Bay Mud's tunings, its room scaled from half to one and a half times.
  Echoes go into the reverb too.
- **The mix** is soft-clipped above -2.5dB, so a pile-up of hits rounds off.
- **Drive and grit** on the whole mix, at the bottom of the Mixer page: Bay Mud's
  saturation and crusher (`synth/drive.h`), after the delay and reverb return, before the
  master level. They need no buffers, 8 bytes in all, and at 0 the mix is untouched.

### Modulation

`components/sistra/include/sistra/mod.h`. Each sound has, at the bottom of the Sound page:

| Setting | What it does |
|---|---|
| LFO to | Off, pitch (±12 semitones at full depth), cutoff (±4 octaves), level (×0 to ×2) or start (±half the sample, at the hit) |
| Shape, rate | Sine, triangle, ramp, square, S&H or smooth random; 1/16 to 8 bars with the tempo, or 0.1 to 16Hz |
| Restart | **Free:** the track's own LFO, shared by its hits and started with the pattern. **Each hit:** every hit runs its own from the start of its cycle. **Each shake:** shared, and a shake of the board starts it again |
| Depth | -100% to 100%. A step can lock it |
| Filter env | Where a decay-only envelope starts the cutoff, ±4 octaves, falling to it over the envelope's decay: plucks and kicks. A step can lock it |
| Velocity to cutoff | Harder hits open the filter (or close it), up to 4 octaves at full velocity |
| Tilt X to, tilt Y to | The board's tilt (`docs/hardware.md`) to any of the LFO's targets, with a depth each |

- **Once a block.** A modulated hit works out its pitch, cutoff and level every 2ms,
  between the frame loops, which don't change: pitch through the read step, level through
  the gain ramp the track's level already uses, and the cutoff by setting the filter again,
  only when it moved. A hit with none of it plays exactly as before.
- **A shake** can also play a track: Shake plays and Times on the Project page stutter the
  chosen track 1 to 8 times, 1/16 apart, whether or not the pattern is playing.

### Trimming and cropping

Start, End and the loop's start are kept as 1/65536 of the sample, so trims are fine
enough on a minute-long sample. On the Sound page, `-` and `=` move them 5ms, Shift 1/64
of the sample and Fn 1/8; the digits jump to tenths. `z` zooms the waveform in around the
marker, x4, x16 and x64 (never under 64 frames), then back to the whole sample. Zoomed,
the marker stays in the middle; the zoom stays as you move between the three markers; and
every view uses the whole sample's height scale, so a quiet tail looks quiet. It used to
zoom by itself on reaching a marker, which made Start and End look zoomed differently,
since they show different parts of the sound.

Crop writes the trimmed part from the pool to a new WAV beside the original, at the
pool's rate, named `name crop.wav` (then `crop 2` and on), and loads it like any sample.
An ADPCM sample is written out decoded and goes back in as ADPCM, so it's coded a second
time, with a little more hiss.
The worker reads the pool through a RAM buffer, since the SD card's DMA can't read mapped
flash. The original file is never changed.

## The sequencer

`components/sistra/src/project.cpp`, `player.cpp`:

- **The grid.** 16 tracks of up to 64 steps, in 16 patterns, and a chain of up to 32
  patterns with repeats.
- **Each track** has its own length and step size, from 1/64 to 1/4 with triplets, so
  tracks can run at different lengths against each other. A pattern lasts as long as its
  longest track.
- **A step** has velocity, length (in eighths of a step, up to about 32 steps, for pads),
  chance, a ratchet of up to 4 hits, and a nudge early or late of up to half a step.
- **Locks.** A step can change any of these for itself, Elektron-style: pitch, start,
  cutoff, resonance, level, the two sends, which sample, direction, LFO depth and the
  filter envelope. Up to 1024 locks and 2048 steps a project.
- **Swing** from 50% (straight) to 75%, on the off-beat of each pair of steps.
- **Bay Mud's code, shared:** its binary reader and writer (`seq/binary_io.h`) and tap
  tempo (`seq/tap_tempo.h`). Sistra's sequencer is its own, because Bay Mud's sends MIDI
  and has 8 tracks of chords.

### Where it runs

The player runs on the audio task, once per block, before the voices render. Ticks are 96
to the beat, kept to 1/65536 of a frame, so the tempo doesn't drift. A tick that falls
inside a block places its hits at their frame offsets. Swing, nudges and ratchets are
worked out to the frame too, and a step nudged early plays during the step before.

The project is shared with the UI, which edits it under a mutex. The audio task only ever
tries the mutex. If the UI has it, the player keeps time without it: hits already placed
still land, and new ones are placed a block or two late. The desktop tests skip one block
in three and check that no hit is more than two blocks late and none drift.

## MIDI

USB MIDI device only, named "Sistra Cardputer".

| In | Does |
|---|---|
| Clock, with Project > Clock on MIDI | Four ticks per clock. The three between clocks are spread over the time the last clock took, and the tempo shown is measured from them |
| Start, Stop, Continue | Followed when on MIDI clock |
| Notes on the drum channel (10 by default) | Play the track with that note: 36 is track 1, up to 51 for track 16, or each track's own note from the Sound page |
| Notes on channel *n* (1 to 16, not the drum channel) | Play track *n* chromatically, from middle C |

Nothing is sent out yet.

## Recording

`platform::AudioOut` reads as well as writes for Sistra. One I2S port carries both, since
they share the codec's clocks. The ES8311's ADC output (ASDOUT) is on GPIO46, and the mic,
an analog MEMS, goes into MIC1P/MIC1N.

The codec's ADC is set up after the DAC, with these values from M5Unified's
`_microphone_enabled_cb_cardputer_adv` and Espressif's `es8311.c`:

| Register | Value | Setting |
|---|---|---|
| 0x01 | 0xBF | ADC and DAC clocks on |
| 0x0E | 0x02 | Analog PGA and ADC modulator powered up |
| 0x14 | 0x10 \| pga | Mic in, preamp 0 to 30dB in 3dB steps; 24dB at start |
| 0x15 | 0x40 | Ramp |
| 0x16 | 2 | +12dB digital gain |
| 0x17 | 0xBF | ADC volume 0dB |
| 0x1B | 0x0A | High-pass filter |
| 0x1C | 0x6A | Equalizer bypassed, DC offset cancelled |
| 0x44 | 0x08 | ADC data to ASDOUT |

Bay Mud calls `begin()` with no mic and is unchanged.

The audio task gives each block of the mic or the output to a 16,384-frame (half a
second) ring. The worker writes the ring to the WAV, so the SD card can be slow for a
moment without losing anything; if it falls further behind, the log says frames were
lost. A recording can wait for a sound over about -30dB before it starts, and stops by
itself at 60 seconds.

## Memory

No PSRAM, so everything is in the S3's internal RAM. Static RAM is 250KB of 328KB:

| Part | Size |
|---|---|
| `sistra::Engine`: voices, delay, reverb | 92KB, 12KB of it the voices' ADPCM windows |
| `sistra::Capture`: the recording ring | 32KB |
| `sistra::Project` | 21KB |
| The screen's frame | 32KB |
| `sistra::Pool`: the directory | 8KB |

The audio path's code is in IRAM too, about 12KB with the ADPCM decoder (see CPU). Free
heap on the board, playing `stress-adpcm.sis`, was 38KB, and 32KB at its lowest since
start-up. `sistra-bench` has 16KB less, for a buffer of its own: it measured 22KB.

Modulation and the IMU added 3KB of static RAM (258,572 bytes to 261,564, in `pio run -e
sistra`): 12 bytes a sound and 2 for the shake in `Project` (and as much again in its decode
scratch, on the heap), about 60 bytes a voice and 24 a track in `Engine`, and 16 bytes in
each of the player's 48 queued hits, whose modulation is kept to 14 bytes for that reason.
With the motion task's 3KB stack, the heap should be about 6KB lower than the figures
above. That's not yet measured on a board. `sistra-bench`'s own buffer went down from
16KB to 12.8KB to make room.

## CPU

The voices are nearly all of it. `sistra-bench` (below) measured, on a board with 14
samples in the pool, as a share of the 2ms each block has:

| Load | Average | Peak |
|---|---|---|
| The delay and reverb alone | 4% | 4% |
| 8 voices | 17% | 18% |
| 24 voices, both sends | 42% | 43% |
| 24 voices, low-pass on all | 47% | 49% |
| 24 voices, a mix of the three filters, half reversed, pitches spread | 52% | 55% |
| 24 voices, two octaves up | 52% | 62% |
| 24 ADPCM voices, both sends | 52% | 67% |
| 24 ADPCM voices, low-pass on all | 57% | 71% |
| 24 ADPCM voices, the mix | 60% | 76% |
| 24 ADPCM voices, two octaves up | 76% | 90% |

An ADPCM voice costs about a fifth more than a 16-bit one at its own pitch, and half as
much again two octaves up, where it decodes four frames for every one it plays. Its
peaks are all in the first block, where 24 voices start at once and each decodes the
frames it's about to play; after that, two octaves up, 2 blocks in 1,000 went over 80%.
Getting there took three changes, each measured on the board:

- **Decoding as far as the voice plays.** A voice decoded a whole block of 256 frames on
  entering it. Voices that start together, as a beat's do, enter their next block in the
  same 2ms, so every fourth audio block did all the decoding: `stress-adpcm.sis` peaked
  at 130%. Now each voice decodes, before a run of frames, what that run will read.
- **No checks in the frame loop.** `prepareWindow()` works out how many frames can play
  reading only what's decoded, so the loop reads the window as the 16-bit one reads
  flash; a loop's jump ends the run early. The host's tests build with
  `SISTRA_CHECK_WINDOW`, which stops on any read outside it, and play 2,000 random notes
  as ADPCM and as the same frames in 16-bit, which must match to the bit.
- **Tables, and state in registers.** The decoder looks up each step's move and next
  index. And the window is a struct of its own: passing the block's state to the
  window's functions had made the compiler keep it all in memory, which made 16-bit
  voices 12% slower too (47% for 24, not 42%) until they were apart.
The sequencer, the mic and the meters come on top, and Diagnostics on the System page shows
the whole of it while playing.

**Modulation**, not yet measured on a board: `sistra-bench` has two loads for it, "24
voices, mixed, mod" and "ADPCM 24, mixed, mod", with an LFO on every voice's cutoff (half
the voices their own, half their track's) and tilt on their pitch. On the desktop, the
same on 24 low-pass voices cost 4% more than without.

Two things got it there from an average of 61-74% and peaks of up to 93%:

- **`Voice::render` works in runs.** What changes frame by frame (position, envelope,
  filter state) is copied into locals for the block, since the buses it writes could
  otherwise be the voice's own floats, and the compiler reloaded and stored them every
  frame. The block is split at the start, release and fade offsets, so the frame loop has
  no countdowns, and each filter type has its own loop. `host/tests/sistra_voice_reference.h`
  is a frozen copy of the old voice, and a test plays the same random notes through both:
  they match within 1e-5.
- **The hot path is in IRAM.** `components/sistra/linker.lf` puts `voice`, `engine` and
  `effects` there. The pool's samples stream through the flash cache from all over 6.7MB,
  and code in flash could be pushed out and fetched again. The gap between average and peak
  went from about 16 points to 2, though the two changes were measured together.

### Measuring it on a board

```bash
pio run -e sistra-bench -t upload
```

It waits 15 seconds for a serial monitor, then plays each load above for 2 seconds on the
audio task, twice, with voices reading the pool's own samples from flash, logs each with
its peak's block and how many blocks went over 80%, and starts as usual
(`firmware/main/sistra/sistra_bench.cpp`). 16-bit loads use the pool's 16-bit samples and
ADPCM loads its ADPCM ones; with none of a kind, a RAM sawtooth, or about a second of the
first sample coded into RAM, which read a little cheaper than flash.

`make demos` in `host/` also writes `out/stress.sis`, `out/stress-nofilter.sis` and
`out/stress-adpcm.sis`: the demo's samples on all 16 tracks, keeping all 24 voices going
through the player, the last with its samples kept as ADPCM. Put one in `/sistra/projects`
on a card with the demo's samples, play it, and read the System page. Opening
`stress-adpcm.sis` loads its samples into the pool as ADPCM, so a `sistra-bench` after it
reads ADPCM from flash. Played with ADPCM's first version it had no underruns, though
it peaked at 130%.

The desktop's `make bench` is a rough guide only. It makes 24 unfiltered voices 1.5× Bay
Mud's heaviest preset and filtered ones 3×, where the board finds filters add about a
tenth.

## On the desktop

The `sistra` component has no hardware code, so `host/` runs all of it:

- `make test`: the pool, WAV reading, voices, engine, project file, player timing, and
  the pages through key scripts against `FakeSistra`.
- `make ui`: every Sistra screen in `host/out/ui/sistra_*.png`, and the splash frame by
  frame in `sistra_splash_anim/`.
- `make render`: `out/sistra_demo.wav`, a made-up kit through the player.
- `make bench`: the engine's cost against Bay Mud's synth.
- `make adpcm`: the demo from 16-bit samples and from ADPCM ones, with and without the
  look-ahead encoder, and the difference 24dB up, in `out/`, with each sample's SNR.

## Still to check on a board

- The mic: the codec registers, the gain range, and whether the ADC needs its second of
  warming up.
- The underrun count while playing `stress.sis`, with the sequencer and the mic on top.
- Free heap while recording and while opening a project.
- How fast samples load from the SD card, and how long the audio is muted.
- Following MIDI clock from real gear.
- Whether the SD card can run at 40MHz instead of 20MHz.
- Whether a ring's worth of recording survives the SD card at its slowest.
