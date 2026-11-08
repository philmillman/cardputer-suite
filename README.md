# Bay Mud Cardputer firmware

Custom firmware for the M5Stack Cardputer-ADV, with two modes used one at a time:

- **Guitar Synth:** six-voice synth played from a Fishman TriplePlay, one voice per string.
- **Sequencer:** 8-track polyphonic MIDI sequencer with arps, MIDI effects, and LFOs and
  envelopes that can be assigned to CCs.

## Status

Milestone 1 of 7 is done: the MIDI, synth and sequencer code runs and is tested on a
desktop.

Milestone 2 is mostly done: the bring-up firmware runs on a Cardputer-ADV. The screen,
keyboard, audio jack and USB MIDI work, and six voices fit on every preset, with a 58% peak.
USB host mode (Fn+h) works with an H4MIDI and a minichord, and MIDI works both ways through
the H4MIDI. Still to test: microSD, DIN MIDI, USB-to-audio latency, the H4MIDI hub route,
and how much power host mode supplies. Results are in
`docs/bringup.md`. The Guitar Synth and Sequencer screens and the synth profile data aren't
written.

## Running it on a desktop

Needs clang++ and Python 3. Run from `host/`:

```bash
make test
```

```bash
make render
```

```bash
make bench
```

`make render` writes WAV files to `host/out/`. `tools/analyze_wav.py` scans them for
clicks and dropouts.

The TriplePlay simulator is `host/tools/tripleplay_sim.py`. Sending real MIDI with it
needs `pip install mido python-rtmidi`, and that path hasn't been run yet.

## Building the firmware

Needs PlatformIO, which downloads ESP-IDF and the compiler itself. Run from `firmware/`:

```bash
pio run
```

```bash
pio run -e release
```

`bringup` is the default build, with USB MIDI plus a serial port for logs. `release` is USB
MIDI only. Flashing steps are in `docs/bringup.md`.

## Layout

| Path | What it holds |
|---|---|
| `firmware/components/midi` | Parsers, USB-MIDI packets, the queue between cores |
| `firmware/components/synth` | Voices, effects, presets, TriplePlay input handling |
| `firmware/components/seq` | Sequencer, arps, MIDI effects, CC modulation, step storage |
| `firmware/components/platform` | Audio, keyboard, display, USB MIDI, DIN MIDI, SD drivers |
| `firmware/main` | The bring-up app, which the real app replaces later |
| `host/` | Tests, WAV renderer, benchmark, TriplePlay simulator |
| `docs/hardware.md` | Power, USB and memory findings from the schematics |
| `docs/cc-modulation.md` | How the LFOs and envelopes on CCs behave |
| `docs/bringup.md` | What to test when the Cardputer arrives |
| `docs/addon-design.md` | Design for a cap with USB MIDI host and TRS MIDI |

The `midi`, `synth` and `seq` components don't touch hardware, so the same code runs on the
desktop and the device.
