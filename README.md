# Bay Mud Cardputer firmware

![The Bay Mud startup screen: the logo beside a red skull, and "Press any key"](docs/images/splash.png)

Custom firmware for the M5Stack Cardputer-ADV, with three modes used one at a time:

- **Guitar Synth:** six-voice synth played from a Fishman TriplePlay, one voice per string.
  It has factory and user presets, macro knobs and effects, MIDI learn, and program change.
- **Sequencer:** 8-track polyphonic MIDI sequencer with arps, MIDI effects, step entry and
  live recording, playing the internal synth or external gear through synth profiles.
- **LFO:** 16 LFOs and envelopes sent to CCs on external gear, free-running or synced to
  MIDI clock, with a scope. It reads CC charts and ready-made setups for 17 devices from
  the SD card, and never sends a CC that would save, erase or reset the device.

| Guitar Synth | Sequencer | LFO |
|---|---|---|
| ![Perform page](docs/images/screen-synth-perform.png) | ![Patterns page](docs/images/screen-seq-patterns.png) | ![Slots page](docs/images/screen-lfo-slots.png) |

The board starts in the mode used last. The mode menu (Fn+`` ` ``) switches modes, which
restarts the board. Every mode ends with the same System page: USB role, volume,
brightness, SD card, battery, the startup sound and the flasher.

## Workshop Cardputer

The repo also holds a second firmware for the same board, built separately: **Workshop
Cardputer** browses the Music Thing Modular Workshop Computer's program cards and writes
one to the card in a Computer over USB, from the SD card or fetched over WiFi.
[docs/cards.md](docs/cards.md) has how it works, how to build it, and what's still to be
checked on a board.

## Sistra Cardputer

![Sistra Cardputer's start-up: Sistra's logo, with rings rippling out](docs/images/sistra-splash.gif)

A third firmware, made for [Sistra](https://sistra.bandcamp.com/): a 16-track sampler and
step sequencer, for drum hits as well as loops, pads and drones. Samples come from
`/samples` on the SD card or the built-in mic, and play from a 6.7MB pool in flash. Steps
can lock any of a sound's settings for themselves, and there's a delay, a reverb, choke
groups, recording from the mic or its own output, and MIDI clock and notes in. It has its
own flash layout, so **flashing it replaces Bay Mud and Workshop Cardputer**.
[docs/sistra.md](docs/sistra.md) has how it works and what's still to be checked on a
board.

## Starting up

After a moment of black screen, the red skull's lid cracks open, and the Bay Mud logo flies
out and lands beside it, while a synthesized voice sings "Bay Mud" over E-flat major, then C
major. Then the splash waits for any key; the System page can turn the wait and the sound
off. Holding `` ` `` at power-on starts as a USB device and opens the mode menu, which is the
way back to a computer from host mode. [docs/ui.md](docs/ui.md#starting-up) has the details,
the animation as a GIF and the sound as a WAV.

## Status

**Works on the board:**
- All three modes, with presets, projects and LFO setups kept in flash, and synth profiles
  read from the SD card.
- The screen, keyboard, audio jack, microSD and USB MIDI in both roles. USB host mode works
  with an H4MIDI and a minichord, and MIDI goes both ways through the H4MIDI.
- Six voices on every preset, at a 58% peak CPU load.
- The header shows the battery on every page: its charge, a bolt while charging, or a plug
  when it's on USB with the side switch off.

**Still to check:**
- The device presets on real gear. So far only the desktop tests check them, and Pluto
  may not respond to CCs at all.
- DIN MIDI, USB-to-audio latency, the H4MIDI hub route, and how much power host mode
  supplies. See [docs/bringup.md](docs/bringup.md).
- A real TriplePlay. So far the Guitar Synth has only been played from other MIDI
  controllers.
- The battery states. The board has no charge-status line, so the header's charging bolt
  and switched-off plug are inferred from the battery voltage and USB. The thresholds come
  from the schematic and one charger, not measurements.
- Per-track synth sounds in the Sequencer. They pass the desktop tests and are on the
  board, but haven't been played much yet.

Bluetooth MIDI was tried and taken out: it needs about 47K of RAM that the audio modes
don't have. [docs/bluetooth-midi-notes.md](docs/bluetooth-midi-notes.md) has what we
learned.

## Running it on a desktop

Needs clang++ and Python 3. Run from `host/`:

```bash
make test
```

```bash
make ui
```

```bash
make render
```

```bash
make sting
```

```bash
make bench
```

`make test` runs the MIDI, synth, sequencer and UI tests, Workshop Cardputer's and Sistra
Cardputer's. `make ui` saves every screen to `host/out/ui/` as a PNG, drawn by the same
code as the device, including the splash animations a frame every 50ms. `make render`
writes WAV files of the synth to `host/out/`, and Sistra Cardputer playing a made-up kit,
and `tools/analyze_wav.py` scans them for clicks and dropouts. `make sting` renders the
startup sound to `host/out/sting.wav`.

The TriplePlay simulator is `host/tools/tripleplay_sim.py`. Sending real MIDI with it
needs `pip install mido python-rtmidi`, and that path hasn't been run yet.

## Building the firmware

Needs PlatformIO, which downloads ESP-IDF and the compiler itself. Run from `firmware/`:

```bash
pio run -e app -t upload
```

| Build | What it is |
|---|---|
| `app` | The default: the firmware, with USB MIDI plus a serial port for logs |
| `app-release` | The firmware with USB MIDI only |
| `bringup`, `diag`, `release` | The hardware test page from `docs/bringup.md` |
| `cards`, `cards-diag` | Workshop Cardputer, a separate firmware: see [docs/cards.md](docs/cards.md) |
| `sistra`, `sistra-release` | Sistra Cardputer, a firmware on its own: see [docs/sistra.md](docs/sistra.md) |

Bay Mud and Workshop Cardputer can both be on the board, one per app slot, and each
restarts into the other from its own menu. `app` and the bring-up builds upload to the
first slot and start there; `cards` uploads to the second and starts there. Neither
touches the other's slot, settings or files. To put both on a board:

```bash
pio run -e app -t upload
```

```bash
pio run -e cards -t upload
```

The board then starts in Workshop Cardputer; Fn+`` ` `` goes to Bay Mud.

Sistra Cardputer goes on a board by itself, with its own partition table, and replaces
both:

```bash
pio run -e sistra -t upload
```

To flash, press Fn+b on a running board, or switch it off and hold G0 while plugging in
USB.
[docs/bringup.md](docs/bringup.md#flashing) has the full steps. After adding a source file,
run `pio run -e app -t clean` first, or the link can miss it.

## Web flasher

`web/` is a page that flashes Bay Mud (`app`), Workshop Cardputer (`cards`), or both, or
Sistra Cardputer (`sistra`) on its own, from Chrome or Edge, over Web Serial, with no
PlatformIO. It writes the same images to the same places as the uploads above: the
bootloader, partition table and `otadata`, then each chosen firmware in its own slot. With
both, it asks which one to start in. It never writes `nvs` or `storage` unless "Erase
everything first" is ticked. All three manuals are on it too, as web pages and PDFs,
under `/manual/`.

To build it, which runs `pio run` for `app`, `cards` and `sistra` and `make_manual.py` for the
manuals, and puts the page, the images, a manifest and the manuals in `web/dist/`
(`--skip-build` and `--skip-manual` package the last ones as they are):

```bash
python3 -I web/build.py
```

To try it on this computer (Web Serial works on localhost):

```bash
python3 -m http.server -d web/dist 8000
```

To put it on Cloudflare at the domain in `web/wrangler.jsonc`, from `web/`:

```bash
npx wrangler deploy
```

## Layout

| Path | What it holds |
|---|---|
| `firmware/components/midi` | Parsers, USB-MIDI packets, the queue between cores |
| `firmware/components/synth` | Voices, effects, presets, macros, TriplePlay input, the startup sound |
| `firmware/components/seq` | Sequencer, arps, MIDI effects, CC modulation, recording, project files |
| `firmware/components/platform` | Audio, keyboard, display, USB MIDI, DIN MIDI, SD and battery drivers |
| `firmware/components/ui` | Screens, widgets, splash art, key handling, settings and profiles, with no hardware |
| `firmware/components/cards` | Workshop Cardputer: the card writer and its screens, with no hardware |
| `firmware/components/sistra` | Sistra Cardputer: the pool, voices, sequencer, recording and screens, with no hardware |
| `firmware/main/app` | The app: start-up, engines, storage |
| `firmware/main/cards` | Workshop Cardputer: start-up, settings, the task that writes a card |
| `firmware/main/sistra` | Sistra Cardputer: start-up, the audio and worker tasks, the pool in flash, SD files |
| `firmware/main/bringup.cpp` | The bring-up test page |
| `host/` | Tests, WAV and UI renderers, benchmark, TriplePlay simulator, splash art tool, Workshop Computer card fetcher |
| `web/` | The web flasher: the page in `src/`, `build.py` to package it with both firmwares |
| `profiles/` | An example synth profile, for `/profiles` on the SD card |
| `midi/` | Device CC charts and LFO setups, for `/midi` on the SD card (CC BY-SA 4.0) |
| `docs/manual.pdf` | Bay Mud's user manual, in the splash screen's style. `make manual` in `host/` rebuilds it, with the other two and the web pages of all three |
| `docs/workshop-manual.pdf` | Workshop Cardputer's user manual, in the same style |
| `docs/sistra-manual.pdf` | Sistra Cardputer's user manual, in the same style |
| `docs/sistra.md` | How Sistra Cardputer works: flash layout, the pool, timing, recording, memory |
| `docs/ui.md` | The app's keys, pages, splash, battery and storage, and the board checks |
| `docs/cc-modulation.md` | How the LFOs and envelopes on CCs behave |
| `docs/hardware.md` | Power, USB and memory findings from the schematics |
| `docs/bringup.md` | Bring-up tests and their results |
| `docs/addon-design.md` | Design for a cap with USB MIDI host and TRS MIDI |

The `midi`, `synth`, `seq` and `ui` components don't touch hardware, so the same code runs on
the desktop and the device.
