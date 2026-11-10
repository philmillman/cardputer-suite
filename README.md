# Bay Mud Cardputer firmware

Custom firmware for the M5Stack Cardputer-ADV, with three modes used one at a time:

- **Guitar Synth:** six-voice synth played from a Fishman TriplePlay, one voice per string.
- **Sequencer:** 8-track polyphonic MIDI sequencer with arps, MIDI effects, and LFOs and
  envelopes that can be assigned to CCs.
- **LFO:** LFOs and envelopes sent to CCs on external gear.

## Status

Milestone 1 of 7 is done: the MIDI, synth and sequencer code runs and is tested on a
desktop.

Milestone 2 is mostly done: the bring-up firmware runs on a Cardputer-ADV. The screen,
keyboard, audio jack and USB MIDI work, and six voices fit on every preset, with a 58% peak.
USB host mode (Fn+h) works with an H4MIDI and a minichord, and MIDI works both ways through
the H4MIDI. Still to test: microSD, DIN MIDI, USB-to-audio latency, the H4MIDI hub route,
and how much power host mode supplies. Results are in `docs/bringup.md`.

All three modes of the app work: Guitar Synth, Sequencer and LFO, with synth profiles from
SD. The branded startup screen is still a placeholder. See `docs/ui.md`.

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

```bash
make ui
```

`make ui` saves every UI screen to `host/out/ui/` as a PNG. `make render` writes WAV files
to `host/out/`, and `tools/analyze_wav.py` scans them for clicks and dropouts.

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

`app` is the default build: the real firmware, with USB MIDI plus a serial port for logs.
`app-release` is USB MIDI only. `bringup`, `diag` and `release` are the hardware test page
from `docs/bringup.md`, which also has the flashing steps.

## Layout

| Path | What it holds |
|---|---|
| `firmware/components/midi` | Parsers, USB-MIDI packets, the queue between cores |
| `firmware/components/synth` | Voices, effects, presets, TriplePlay input handling |
| `firmware/components/seq` | Sequencer, arps, MIDI effects, CC modulation, step storage |
| `firmware/components/platform` | Audio, keyboard, display, USB MIDI, DIN MIDI, SD drivers |
| `firmware/components/ui` | Screens, widgets, key handling and settings, with no hardware |
| `firmware/main/app` | The app: start-up, engines, storage |
| `firmware/main/bringup.cpp` | The bring-up test page |
| `host/` | Tests, WAV and UI renderers, benchmark, TriplePlay simulator |
| `profiles/` | An example synth profile, for `/profiles` on the SD card |
| `docs/hardware.md` | Power, USB and memory findings from the schematics |
| `docs/cc-modulation.md` | How the LFOs and envelopes on CCs behave |
| `docs/bringup.md` | What to test when the Cardputer arrives |
| `docs/ui.md` | The app's keys, pages and storage, and the phase checks |
| `docs/addon-design.md` | Design for a cap with USB MIDI host and TRS MIDI |

The `midi`, `synth`, `seq` and `ui` components don't touch hardware, so the same code runs on
the desktop and the device.
