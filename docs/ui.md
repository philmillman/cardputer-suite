# App UI

The app replaces the bring-up status page. It has three modes, run one at a time:

- **Guitar Synth:** six voices played from the guitar.
- **Sequencer:** 8 tracks, with arps and MIDI effects.
- **LFO:** LFOs and envelopes sent to CCs on external gear.

The board starts in the mode used last. Changing mode restarts it, so only that mode's
engines take up memory.

**Status:** phase 1 of 4. The shell, System page and settings work. Each mode has a
placeholder page until its own phase:

| Phase | What it adds |
|---|---|
| 1 | Shell, splash, mode menu, System and Diagnostics pages, settings in flash |
| 2 | Guitar Synth: perform view, macros and FX, guitar setup, MIDI monitor, MIDI learn |
| 3 | Sequencer: pattern overview, step editor, live record, track settings, save and load |
| 4 | LFO mode, with 16 slots and a scope, and synth profiles from SD |
| Last | The branded startup screen |

## Keys

| Key | Action |
|---|---|
| `;` `.` `,` `/` | Up, down, left, right. On a play view, where plain keys play notes, use Fn with them |
| `-` `=` | Change the selected value. Hold Shift or Fn for bigger steps |
| Enter | Open, toggle or confirm |
| `` ` `` or Del | Back |
| Tab, Shift+Tab | Next or previous page |
| Fn+1 to Fn+9 | Go to a page |
| Fn+`` ` `` | Mode menu |
| Fn+x | Panic: silence everything, on any screen |
| Fn+b | Restart into the flasher, after a confirm |

Dialogs start on **No**, so a stray Enter does nothing. Left and right switch to Yes, or
press `y`.

## Starting up

The splash shows while the drivers start, for at least 1.2 seconds. A driver that fails, or
a crash on the last run, is listed there, and the splash then stays up for 4 seconds.

**Hold `` ` `` while the splash shows** to start as a USB device and open the mode menu. The
USB role is remembered across power-off, so this is the way back to a computer from host
mode.

## System page

The last page in every mode.

| Row | What it does |
|---|---|
| USB role | Device or host. Changing it restarts the board |
| Connection, USB device | What's on the other end of USB |
| USB traffic | MIDI in, and in host mode packets out and errors |
| Volume | Output level, 0dB at the default. 1dB steps, or 6dB with Shift |
| Brightness | 5 to 100% |
| SD card | Enter runs the write and read test |
| Flash storage | Space used in the internal storage partition |
| Diagnostics | CPU, voices, underruns, heap, task stacks, last key and uptime |
| Flash mode | Restarts into the flasher |

Volume, brightness, mode and USB role are saved to NVS 2 seconds after the last change.

## Storage

| Where | What |
|---|---|
| NVS | Settings |
| `storage` partition, LittleFS at `/data` | User presets and projects, from phase 2 |
| microSD at `/sd` | Synth profiles, and exports and backups, from phase 2 |

The `storage` partition is new in `partitions.csv`, after the 4MB app. It's formatted on
first use. A missing SD card is never an error.

## Building

From `firmware/`:

```bash
pio run -e app -t upload
```

`app` is now the default build, with a log port. `app-release` is USB MIDI only. The
`bringup`, `diag` and `release` builds are unchanged.

## Checking screens on a desktop

The `ui` component doesn't touch hardware, so it builds on a desktop too. From `host/`:

```bash
make ui
```

This plays the key scripts in `host/tools/ui_render.cpp` and saves each screen to
`host/out/ui/` as a PNG at twice the size. `make test` covers key handling, settings
storage and the System page. The device and the renderer draw the same pixels: the
framebuffer holds palette indexes, and the display converts them as it sends.

## How it's built

- `firmware/components/ui`: the canvas, the 5x7 font at three sizes, the palette, key
  mapping, the page router, widgets and the shared screens. Screens reach the board only
  through `ui::SystemModel`, which the firmware implements and the host fakes.
- `firmware/main/app`: start-up, engines, storage and `BoardSystem`.
- `platform::Display::pushIndexed` sends the frame in strips of 8 rows, and skips strips
  that haven't changed. The UI redraws every 50ms on core 0, below the sequencer's
  priority.

## Phase 1 checks on the board

- [ ] The splash shows, then the placeholder page for the saved mode.
- [ ] Tab and Fn+1 and Fn+2 move between pages. The dots in the header follow.
- [ ] Every key in the table above does what it says.
- [ ] System: volume changes the level at the jack, and brightness changes the screen.
      Both survive a power cycle.
- [ ] SD card: Enter reports the card's size.
- [ ] Flash storage shows space used, not an error.
- [ ] USB role: switch to host, and the minichord still plays. Power off and on: it comes
      back as a host.
- [ ] Hold `` ` `` at power-on: it starts as a device, and the mode menu opens.
- [ ] Mode menu: each mode restarts into its own placeholder. LFO mode shows "Audio: off in
      this mode" on Diagnostics.
- [ ] Diagnostics: underruns stay at 0 while flipping pages quickly with notes playing.
- [ ] Fn+b, then Yes, reaches the flasher.
