# App UI

The app replaces the bring-up status page. It has three modes, run one at a time:

- **Guitar Synth:** six voices played from the guitar.
- **Sequencer:** 8 tracks, with arps and MIDI effects.
- **LFO:** LFOs and envelopes sent to CCs on external gear.

The board starts in the mode used last. Changing mode restarts it, so only that mode's
engines take up memory.

**Status:** done: all four phases, and the startup screen.

| Phase | What it adds |
|---|---|
| 1 | Shell, splash, mode menu, System and Diagnostics pages, settings in flash |
| 2 | Guitar Synth: perform view, macros and effects, guitar setup, MIDI monitor, MIDI learn, keys |
| 3 | Sequencer: pattern overview, step editor, live record, track settings, save and load |
| 4 | LFO mode, with 16 slots and a scope, and synth profiles from SD |
| Last | The startup screen |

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

## Header

Every page has the same header: the mode on the left, then the page's title, a dot per page,
the USB state, and the battery at the right edge. The battery icon has three states:

| Icon | State | System page's Battery row |
|---|---|---|
| Fill and a number: green, amber below 40%, red below 15% | On battery | Charge and voltage |
| Yellow lightning bolt, no number | Charging: switch on, plugged in | "charging" and voltage |
| Blue plug, no number | On USB with the side switch off: not charging | "switched off" and voltage |

Only on battery does the voltage say how full it is. Charging, the charge current lifts it,
so it would read nearly full. With the side switch off, the battery is disconnected, and
USB powers the board through a diode, so the reading is USB's 5V less that diode. It also
only charges with the switch on.

The voltage is read from GPIO10 through a 2:1 divider once a second, smoothed, and turned
into a percentage with a LiPo discharge curve. The board has no charge-status line, so
`ui::BatteryMonitor` works the state out from the voltage:
- **Switched off:** a reading over 4.3V. A LiPo cell never goes over about 4.2V, so only
  USB power can read that high. The first reading after power-on counts straight away;
  after that, two in a row.
- **Charging, from a computer:** a host that has set the board up as a USB device means USB
  power.
- **Charging, from a charger:** plugging one in lifts the battery's voltage by tens of
  millivolts at once, and unplugging drops it back. A step of 35mV or more, on two
  readings in a row, turns charging on or off. Turning the switch on while plugged in drops
  the reading from the USB level to the battery's, and that counts as charging too.

A wall charger already plugged in at power-on, with the switch on, isn't noticed until it's
unplugged and plugged back in. The bolt stays on after the battery is full, until it's
unplugged. The 4.3V level is from the schematic, not measured; the Battery row shows the
real voltage for checking it.

## Starting up

![The startup animation](images/splash.gif)

The screen stays black for 0.6 seconds first. Then, while the drivers start, the red
skull's lid cracks open, and the Bay Mud logo rises out and lands beside it. Then the lid
drops shut. That takes 1.4 seconds, and the splash stays up 0.3 seconds more.

**Press any key** then shows under the logo, and the splash waits for a key. That key only
dismisses the splash; it doesn't reach the page underneath. The engines are already
running, so MIDI plays meanwhile. "Press any key" on the System page turns the wait
off, and the splash then closes by itself.

A driver that fails, or a crash on the last run, is listed along the bottom instead of the
status. With the wait off, the splash then stays up for 4 seconds.

**The startup sound** is a synthesized voice singing "Bay Mud" over two chords. "Bay" is on
E-flat major as the logo pops out of the skull, and "Mud" on C major, held with vibrato as
it lands. Between them, E-flat rises to E, G holds, B-flat rises to C on top, and the bass
falls from E-flat to C. It's a formant synthesizer in `synth/sting.h`: a buzz made of the
chord, shaped by four resonators that glide like a vocal tract between B, "ay", M, "u" and
D, with a short reverb. It plays at the current volume, and the System
page can turn it off. Render it with `make sting` in `host/`, to `host/out/sting.wav`;
[images/startup-sound.wav](images/startup-sound.wav) is a copy.

**Hold `` ` `` during the first 1.8 seconds** to start as a USB device and open the mode
menu. The USB role is remembered across power-off, so this is the way back to a computer
from host mode.

The art is in `firmware/components/ui/src/splash_art.h`, made by
`host/tools/make_splash_art.py` (it needs Pillow). It turns `assets/bay-mud-logo.jpg` into
a 1-bit bitmap, and draws the skull from shapes. Run it from `host/`:

```bash
python3 tools/make_splash_art.py ../firmware/components/ui/assets/bay-mud-logo.jpg ../firmware/components/ui/src/splash_art.h preview.png
```

The motion is in `src/splash.cpp`. `make ui` renders it as `splash_t0000.png` to
`splash_t1600.png`, a frame every 50ms.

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

## Sequencer pages

| Page | What it does |
|---|---|
| 1 Patterns | All 8 tracks of the current pattern, with the playhead. Up and down pick a track, as do `1` to `8`. Left and right change pattern. `-` and `=` change tempo |
| 2 Steps | The selected track's steps, 16 at a time |
| 3 Track | Output, channel, length, step size, mute, arp and MIDI effects |
| 4 Project | Tempo, clock, the internal synth's preset, pattern length, clearing, and the save slots |
| 5 System | See below |

On every Sequencer page, Space starts and stops. On Patterns, `m` mutes the selected
track, `t` taps the tempo, `r` arms recording, and Enter opens Steps.

**Outputs.** Each track goes to a profile: the built-in **MIDI out**, which is USB and DIN
together, the built-in internal **Synth**, or a synth profile from SD (see below). Picking
a profile that names a channel moves the track to it. Routing is by channel: if any track
sends a channel to the internal synth, every note on that channel goes there. Clock always goes out. The synth plays one factory preset
for the whole project, set on Project, with a voice for any note on any of its channels. A
new project starts with track 1 on the synth, so it makes sound on headphones.

**Steps page keys.**

| Key | Action |
|---|---|
| Arrows | Move the cursor. Up and down move 8 steps. Past 16 steps, the grid pages |
| Enter | Add the track's last note to an empty step, or clear a step |
| Del | Clear the step |
| `n` `v` `g` `p` `x` | Pick what `-` and `=` change: note, velocity, gate, probability or ratchet |
| `-` `=` | Change it. Shift moves an octave, or 10, or 25% |
| `e` | Key entry: the keys become a piano, `a` as C. `-` and `=` change octave, Enter moves to the next step, and `` ` `` leaves |
| `r` | Recording on or off |
| Space | Play or stop |

In key entry, while stopped, each key adds that note to the cursor's step, or removes it if
it's already there, and plays it. While playing, the keys play the selected track live, and
with recording on they're written in too. A note goes on the nearest step, with its velocity
and a gate from how long it was held, between 10% and 200%. MIDI notes from USB or DIN
behave the same way while playing.

On the grid, a filled step is orange on a synth track and blue on a MIDI track. A dim note
name means the step's probability is under 100%, the bar on the right is velocity, and `x3`
is a ratchet.

**Saving.** The project in use is kept in flash and saved 5 seconds after the last edit, so
it's still there after a restart. Project has 8 save slots. Saving to a used slot, loading
and starting a new project all ask first.

## LFO pages

LFO mode sends LFOs and envelopes to CCs on external gear, with no internal synth. It has
16 slots, and each sends one CC on its own channel.

| Page | What it does |
|---|---|
| 1 Slots | The 16 slots, 8 at a time, each with its CC, channel and a live value bar. Up and down pick a slot, left and right switch between the two sets of 8, Enter opens Edit, and Del turns a slot off |
| 2 Edit | The selected slot: source, synth profile, channel, CC, low and high, then the LFO or envelope settings |
| 3 Scope | The selected slot's value over the last 6 seconds. Up and down change slot |
| 4 Clock | Tempo, clock source, sending clock, CC rate, which notes fire envelopes, and resetting every slot |
| 5 System | See below |

Space starts and stops, `t` taps the tempo, and `-` and `=` change it on Slots.

**LFOs** run while the transport runs. On the internal clock it starts by itself, so the
LFOs move as soon as the mode starts. **Periods** go from 1/16 to 16 bars, and envelope
times from 0 to 4 bars, so both follow the tempo. **Restart on note** starts an LFO's
cycle again on each incoming note.

**Envelopes** fire on notes coming in over USB or DIN. **Notes from** on Clock picks the
channel, or any. The notes aren't passed on. **Every note** fires on each note, **Legato**
only on a note that starts while none are held, and **Each bar** once a bar with no notes
needed. How the stages behave is in `docs/cc-modulation.md`.

**Clock.** With the internal clock, **Send clock** sends MIDI clock and Start/Stop too, so
other gear follows. With an external clock, Start, Stop and tempo come from USB or DIN,
and nothing is sent back.

**CC rate.** Normal sends at most 4 CCs every 2 ticks across all 16 slots, about 384 a
second at 120 BPM, which a DIN cable handles comfortably. With all 16 moving, each slot
updates about 24 times a second. **Fast** doubles that, for USB only. Only changed values
count, so slow LFOs barely use any.

## Synth profiles

A profile names a synth's CCs, so the Track and LFO pages show `74 Cutoff` instead of
`CC74`, and can set the channel the synth listens on. They're text files in `/profiles` on
the SD card, read at start-up. `profiles/example-gm-synth.txt` in this repo explains the
format. A file with a mistake still loads, and the splash says which file and line.

Profiles 0 and 1 are built in: **MIDI out**, and the internal **Synth**, which names CC 1
Vibrato, 64 Sustain and 74 Brightness. Files load after those, in name order, up to 16
profiles in all. Tracks and slots save the profile's number, so adding a file that sorts
before an existing one shifts the ones after it. A number with no profile falls back to
MIDI out.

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
| Startup sound | On or off |
| Press any key | Whether the splash waits for a key |
| Battery | Charge and voltage, or "charging" and the voltage |

Volume, brightness, the startup sound, the key wait, mode and USB role are saved to NVS 2
seconds after the last change.
So is the Guitar Synth sound, so a learned pedal doesn't write flash on every move.

## Storage

| Where | What |
|---|---|
| NVS | Settings, the Guitar Synth sound, guitar setup and MIDI learn, and LFO mode's clock and input settings |
| `storage` partition, LittleFS at `/data` | User presets in `user_presets.bin`, the project in use in `project_working.bin`, save slots in `project1.bin` to `project8.bin`, and LFO slots in `lfo_working.bin` |
| microSD at `/sd` | Synth profiles in `/profiles` |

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
- `ui::SeqMode` holds Sequencer mode's state and does its editing, through
  `ui::SeqBackend`. The sequencer task and the screens share a recursive mutex: the task
  holds it for each tick, and screens hold it while they read or change the project.
  Saving encodes the project under the lock and writes to flash after letting go of it.
- `ui::LfoMode` runs LFO mode on the same sequencer task and lock, with a project that has
  no steps: slot n is `mods[n % 4]` of track n / 4. Its slots save in the project format.
  `Sequencer::gateOn` and `gateOff` let incoming notes fire envelopes without playing
  anything. `ui::ProfileLibrary` holds the built-in and SD profiles.
- `seq/project_io.h` saves a project field by field, with only the used steps, so a typical
  project is a few KB. Loading checks the whole file before it touches the project.
  `seq/recorder.h` places live notes on steps.
- `platform::Display::pushIndexed` sends the frame in strips of 8 rows, and skips strips
  that haven't changed. The UI redraws every 50ms on core 0, below the sequencer's
  priority.

## Splash and battery checks on the board

- [ ] After power-on the screen stays black for a moment before the skull opens.
- [ ] The startup sound sings "Bay" on E-flat major and "Mud" on C major.
- [ ] "Press any key" shows once the logo lands, and a key opens the saved mode's first
  page without also acting on it.
- [ ] With "Press any key" off on the System page, the next start closes the splash
  by itself.
- [ ] Holding `` ` `` at power-on still opens the mode menu, without waiting for a key.
- [ ] The header shows the battery on every page, and the System page's Battery row shows
  a voltage near 4.1V on a charged board.
- [ ] Plug in a wall charger while running: within a few seconds the bolt replaces the
  percentage. Unplug it: the percentage comes back. Watch the Battery row's voltage
  meanwhile; if the step is under 35mV the threshold needs lowering.
- [ ] Connected to a computer, the bolt shows.
- [ ] On USB with the side switch off, the plug shows, and the Battery row reads well over
  4.3V. Switch it on while still plugged in: the bolt shows.

## Phase 4 checks on the board

Copy `profiles/example-gm-synth.txt`, or a profile of your own, to `/profiles` on the SD card
first. Then pick LFO from the mode menu (Fn+`` ` ``).

- [ ] The splash shows no profile errors. On Edit, Synth cycles through the file's profile,
      and its CC names show.
- [ ] A slot set to LFO on a synth's cutoff moves it. Its bar and the scope follow.
- [ ] An envelope slot, with notes from the Mac on the chosen channel, swells and falls
      with them, and the notes don't come out the other side.
- [ ] External clock from the Mac: LFOs stop and start with it, and follow its tempo.
- [ ] Send clock on: another device follows the Cardputer's tempo.
- [ ] Several fast LFOs over DIN: no stuck or late notes on other gear, at Normal rate.
- [ ] Power off and on: the slots and settings are still there.
- [ ] Sequencer Track page: picking the profile moves the track to its channel.

## Phase 3 checks on the board

Pick Sequencer from the mode menu (Fn+`` ` ``) first.

- [ ] Steps: add a few steps on track 1, then Space. They play on the internal synth.
- [ ] Track: set track 2 to MIDI out, add steps, and they reach the Mac or the H4MIDI.
      Clock does too.
- [ ] Key entry while stopped builds a chord on a step, and plays each note.
- [ ] Recording: play along with `r` on, and the notes land on the nearest steps.
- [ ] A MIDI keyboard on USB plays the selected track, and records too.
- [ ] Editing steps while playing doesn't glitch the timing. A MIDI monitor on the Mac
      still shows about 120.01 BPM.
- [ ] Power off and on: the project is still there.
- [ ] Save to slot 1, change things, then load slot 1: it comes back.
- [ ] External clock from the Mac: Start, Stop and tempo follow it.
- [ ] Fn+x stops the sequencer and silences the synth.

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
