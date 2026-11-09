# App UI

The app replaces the bring-up status page. It has three modes, run one at a time:

- **Guitar Synth:** six voices played from the guitar.
- **Sequencer:** 8 tracks, with arps and MIDI effects.
- **LFO:** LFOs and envelopes sent to CCs on external gear.

The board starts in the mode used last. Changing mode restarts it, so only that mode's
engines take up memory.

**Status:** phase 2 of 4. The shell, System page, settings and Guitar Synth mode work.
Sequencer and LFO modes have a placeholder page until their own phase:

| Phase | What it adds |
|---|---|
| 1 | Shell, splash, mode menu, System and Diagnostics pages, settings in flash |
| 2 | Guitar Synth: perform view, macros and effects, guitar setup, MIDI monitor, MIDI learn, keys |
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

## Guitar Synth pages

| Page | What it does |
|---|---|
| 1 Perform | The preset, and a meter for each string with its note and bend. Left and right, or `-` and `=`, change preset. Enter opens the preset list |
| 2 Sound | Macros and effects, and saving the result as a user preset |
| 3 Guitar | Pickup mode, first channel, string order, bend range, velocity gate and hold-off |
| 4 MIDI learn | Program change on or off, and a CC for each macro |
| 5 Monitor | Incoming MIDI, newest first, and the last note on each channel |
| 6 Keys | The keyboard plays the synth, from `a` as C. `-` and `=` change octave |
| 7 System | See below |

**Presets.** There are 16 factory presets, F01 to F16, and 16 user slots, U01 to U16.
Changing preset with left and right goes through the factory presets and then the saved
user ones. A `*` after the name means the sound has changed since it was saved.

**Macros.** These adjust a factory preset without a full patch editor:

| Macro | What it changes | Range |
|---|---|---|
| Brightness | Filter cutoff, or FM index | ±2 octaves |
| Resonance | Filter resonance. Not on FM presets | |
| Attack, Release | Amp and filter envelope times | /8 to x8, /4 to x4 |
| Character | Detune on pads, index decay on FM, sub level on mono | |
| Glide | Mono presets only | 0 to 400ms |
| Ensemble, delay, reverb | The effect settings | |

The first five show 0 for the preset as designed. Glide and the effects start at the
preset's own values. Filter, detune, FM, glide and the effects change notes that are
already sounding. Attack and release take effect from the next note.

**Saving.** On Sound, **Save as new** asks for a name and takes the first free user slot.
On a user preset, **Save** overwrites it and **Delete** removes it, and the sound carries on
as an edit of its factory preset. **Revert** goes back to the saved sound.

**Program change** 0 to 15 picks F01 to F16, and 16 to 31 picks U01 to U16. An empty user
slot is ignored.

**MIDI learn.** Select a macro, press Enter, then move a control. That CC on that channel
now sets the macro, from 0 to 100%. Each control drives one macro, and each macro listens
to one control. Del clears it. The CC still reaches the synth too, so a learned CC 1 also
moves the vibrato.

The monitor shows `U` for USB and `D` for DIN. The guitar settings take effect straight
away, but changing them resets the hold-off queue and the bend range each channel has
been sent.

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
So is the Guitar Synth sound, so a learned pedal doesn't write flash on every move.

## Storage

| Where | What |
|---|---|
| NVS | Settings, and the Guitar Synth sound, guitar setup and MIDI learn |
| `storage` partition, LittleFS at `/data` | User presets in `user_presets.bin`, and projects from phase 3 |
| microSD at `/sd` | Synth profiles, and exports and backups, from phase 3 |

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
- `ui::GuitarSynth` holds Guitar Synth mode's state: the preset and macros, user presets,
  guitar setup, MIDI learn and the MIDI log. It reaches the audio engine only through
  `ui::SynthBackend`, so the same code runs in the desktop tests.
- `synth/macros.h` turns a factory preset and its macros into the preset that plays.
  `Synth::updatePreset` takes an edit without cutting notes.
- `firmware/main/app`: start-up, engines, storage and `BoardSystem`. The UI hands the
  latest sound to the audio task through a slot guarded by a spinlock, so a fast run of
  edits can't lose the last one. The audio task publishes the string meters every 16ms.
- `platform::Display::pushIndexed` sends the frame in strips of 8 rows, and skips strips
  that haven't changed. The UI redraws every 50ms on core 0, below the sequencer's
  priority.

## Phase 2 checks on the board

- [ ] Perform: left and right change preset, and the string meters move while playing the
      minichord or the Mac.
- [ ] Sound: each macro changes a held chord, or the next note for attack and release,
      with no clicks or dropouts. Underruns on Diagnostics stay at 0.
- [ ] Save as new, type a name, then power off and on: the user preset is still there, and
      the board comes back on the same sound.
- [ ] Delete a user preset: the sound keeps playing.
- [ ] Program change from the Mac picks presets. Turning it off on MIDI learn stops that.
- [ ] MIDI learn: bind a knob to Brightness, then turn it. The value follows, and it
      survives a power cycle.
- [ ] Monitor: events from USB show with `U`, and a TriplePlay-style run fills one channel
      per string.
- [ ] Guitar: switching pickup mode to Poly and back still plays.
- [ ] Keys: notes play, nothing sticks after leaving the page with keys held, and Fn+x
      silences everything.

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
