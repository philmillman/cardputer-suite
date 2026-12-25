# App UI

The app replaces the bring-up status page. It has three modes, run one at a time:

- **Guitar Synth:** six voices played from the guitar.
- **Sequencer:** 8 tracks, with arps and MIDI effects.
- **LFO:** LFOs and envelopes sent to CCs on external gear.

The board starts in the mode used last. Changing mode restarts it, so only that mode's
engines take up memory.

A board can also hold [Workshop Cardputer](cards.md), a second firmware, in its other app
slot. Then the mode menu has a fourth row for it, below LFO, and choosing it restarts into
that firmware. Bay Mud's settings stay as they were, so coming back starts the mode used
last. On a board with only Bay Mud, the row isn't there.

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
| Fn+`` ` `` | Mode menu, including Workshop Cardputer when it's on the board |
| Fn+x | Panic: silence everything, on any screen |
| Fn+b | Restart into the flasher, after a confirm |
| Fn+h | A QR code that opens this firmware's manual; Enter or Back closes it |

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

Each firmware has its own splash art over the same status and error text: `SplashScreen`
draws the text, and `BayMudSplash` the skull and logo. Workshop Cardputer's is
`cards::WorkshopSplash` ([cards.md](cards.md#start-up-screen)).

## Guitar Synth pages

| Page | What it does |
|---|---|
| 1 Perform | The preset, and a meter for each string with its note and bend. Left and right, or `-` and `=`, change preset. Enter opens the preset list |
| 2 Sound | Macros and effects, and saving the result as a user preset |
| 3 Guitar | Pickup mode, first channel, string order, bend range, velocity gate and hold-off |
| 4 MIDI learn | Program change on or off, and a CC for each macro |
| 5 Monitor | Incoming MIDI, newest first, and the last note on each channel |
| 6 Keys | The keyboard plays the synth, from `a` as C. `-` and `=` change octave |
| 7 Mod | The sound's two LFOs and four modulation routes, and the board's tilt and shake |
| 8 System | See below |

**Presets.** There are 16 factory presets, F01 to F16, and 16 user slots, U01 to U16.
Changing preset with left and right goes through the factory presets and then the saved
user ones. A `*` after the name means the sound has changed since it was saved.

**Macros.** These adjust the preset that's loaded, factory or user, on the board. Every
setting under them can be changed in the web preset editor (below):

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

**Drive and grit.** Two more effects come before the ensemble, delay and reverb
(`synth/drive.h`), set in the web preset editor (`drive`, `grit`). **Drive** pushes the
synth up to 24dB into a soft clipper and brings the level back down. **Grit** then holds
each sample for up to 24 (down to about 1.3kHz) and cuts it from 16 bits to 4. Both at 0
leave the sound exactly as it was. On the board, a Mod page route to Drive moves it, from
tilt, say. They cost no buffers; together they add about 6% to a preset's CPU on the
desktop.

**Saving.** On Sound, **Save as new** asks for a name and takes the first free user slot.
On a user preset, **Save** overwrites it and **Delete** removes it, and the sound carries on
as an edit of its factory preset (one imported from a file goes back to the first factory
preset). **Revert** goes back to the saved sound.

A user preset is a whole sound: the preset it plays (`synth::Preset`, six per-string patches
and the effects) and its macros over that. Saving a factory sound copies the factory preset
in, so it sounds the same however the factory presets change later.

**Presets on the SD card.** Sound and the preset list have **Import from SD card**, which
lists `/baymud/presets/*.txt` and imports one as a user preset, over the one with the same
name or in the first free slot, and plays it. Its macros start where they change nothing.
Sound's **Export to SD card** asks for a name and writes the sound as it's heard, macros
baked in, to `/baymud/presets/<name>.txt`. The files are text (`synth/preset_io.h`):

```
# Bay Mud preset
format = 1
name = Glass Fog 2
per_string = no
ensemble = 0.25
delay.mix = 0.45
...
engine = pad
cutoff = 5000
...
```

The effects come first, then the patch every string plays. With `per_string = yes` the patch
settings come in `[string 1]` (the high string) to `[string 6]` sections instead. Every key,
its range and the engines that use it are in the table in `synth/params.h`; a value out of
range is clamped, unknown keys are skipped, and missing ones keep their defaults.

**The web preset editor.** `cardputer.philmill.dev/presets/` (`web/src/presets/`) edits every
setting of a preset and plays it with the board's own synth, compiled to WebAssembly
(`make -C host synth-web`, `host/synth-web/`) and run in an AudioWorklet at 32kHz. It plays
from the mouse, the computer's keys or MIDI in, which goes through `synth::GuitarInput`, so
a TriplePlay's string channels play their own strings. It opens and downloads preset files,
and reads and writes `/baymud/presets` on the SD card in Chrome and Edge. The synth module
describes the settings to the page (`sw_params_json`) and reads and writes the files, so the
page and the board can't disagree about the format.

**Modulation.** Every preset has two LFOs and four routes, shared by its six strings, in
`synth/mod.h`. A route takes a source, scales it by its amount (-1 to 1) and adds it to a
target, once a block (2ms):

| Sources | Targets, at amount 1 |
|---|---|
| LFO 1, LFO 2: sine, triangle, ramp, square, sample and hold, smooth random, 0.02 to 20Hz | Pitch ±12 semitones, cutoff ±4 octaves, resonance ±1 |
| Tilt X, tilt Y: -1 to 1 over 40 degrees, from the IMU | Level ×0 to ×2, ramped across the block |
| Shake: jumps to 1 and dies away over about 0.3s | FM index ×¼ to ×4, detune ±50 cents, sub octave ±1 |
| Velocity, key (two octaves either side of middle C), mod wheel, channel pressure | Vibrato depth ±100 cents, LFO 1's rate ×⅛ to ×8 |
| | Delay mix, reverb mix and drive ±1 |

An LFO's **restart** is Free (every note shares it, so they move together), Note (each
note starts its own) or Shake (shared, and a shake starts it again). The delay mix, reverb
mix and drive targets, and LFO 1's rate on a shared LFO, only follow the shared sources: free and
shake LFOs, tilt, shake and the mod wheel. A preset that routes nothing sounds exactly as
it did before modulation.

The Mod page edits the sound's modulation, and the edit is part of the sound, saved with it
like the macros (a `*` shows it, and Revert undoes it). Its Tilt row shows the board's
tilt, and Enter on it takes the way the board is held as level. Without an IMU, the motion
sources stay at 0. In the web editor, the tilt pad and Shake button stand in for the board.

In a preset file the modulation comes after the effects, only when something is routed:

```
lfo1.shape = triangle     # sine triangle ramp square sample_hold smooth
lfo1.trigger = free       # free note shake
lfo1.rate = 4
mod1.source = tilt_x      # off lfo1 lfo2 tilt_x tilt_y shake velocity key mod_wheel pressure
mod1.target = cutoff      # pitch cutoff resonance level fm_index detune sub_level vibrato
mod1.amount = -0.5        #   lfo1_rate delay_mix reverb_mix drive
```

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
| 3 Track | Output, channel, synth sound, voices and level, length, step size, mute, solo, arp and MIDI effects. Enter on Modulators opens the track's four CC modulators |
| 4 Mixer | The 8 tracks side by side: each synth track's level as a fader, and every track's mute and solo |
| 5 Project | Tempo, swing, clock, the internal synth's effects, pattern length, copying and clearing patterns, the save slots, and saving to and opening from the SD card |
| 6 System | See below |

On every Sequencer page, Space starts and stops. On Patterns, `m` mutes the selected
track, `s` solos it, `c` copies the pattern to the next one, `t` taps the tempo, `r` arms
recording, and Enter opens Steps.

**Mute and solo.** While any track is soloed, only the soloed tracks play, and the rest are
dimmed on Patterns. Mute wins over solo, so a soloed track that's also muted stays quiet.
Several tracks can be soloed at once. A track that isn't playing sends nothing from its
modulators either. On Patterns, a soloed track shows a blue `S` and a muted one an orange `M`.

**Swing**, on Project, goes from Off (50%) to 75%. Every second step of each track plays
later, by up to half a step at 75%; about 66% is a triplet shuffle. It follows each track's
step size, and arps and ratchets move with their step. The transport shows it, as `sw62`,
left of the tempo.

**Copying patterns.** `c` on Patterns copies the current pattern to the next one, and Copy
pattern to, on Project, asks for any pattern from 1 to 16. A copy takes every track's steps,
their lengths and the pattern's length in bars. Copying over a pattern that has steps asks
first. When the project's 2048 steps can't hold the copy, nothing changes and a message says
so.

**Mixer.** Left and right, or up and down, pick a track, as do `1` to `8`. `-` and `=` change
a synth track's level by 5% (Shift for 25%), the same Level as on Track; two synth tracks on
one channel share the lower one's. A MIDI track's fader is greyed out and says `MIDI`, since
its level is set on the gear. `m` mutes and `s` solos the selected track.

**Outputs.** Each track goes to a profile: the built-in **MIDI out**, which is USB and DIN
together, the built-in internal **Synth**, or a synth profile from SD (see below). Picking
a profile that names a channel moves the track to it. Routing is by channel: if any track
sends a channel to the internal synth, every note on that channel goes there. Clock always
goes out. A new project starts with track 1 on the synth, so it makes sound on headphones.

**Synth sounds.** Each synth track picks its own factory preset on Track, under Channel:

- **Sound** is the preset. A preset with a different sound per string plays its first
  string's sound here.
- **Voices** is how many of the synth's six voices the track may use, 1 to 6. A track at its
  limit steals from its own oldest note, so a pad can't cut off the bass. The six are shared,
  so tracks that add up to more than six still steal from each other once all six sound. A
  Mono preset always uses one voice and glides between held notes.
- **Level** turns the track down against the others.

**Sound** goes through the 16 factory presets and then the user presets, by name. Picking a
user preset copies its sound into the project, with its macros applied: the first string's
patch, as for factory presets, and the preset's modulation. A `.mud` file carries it, so the project sounds the same on
another board or after the user preset changes or goes. **Synth FX** on Project does the
same for the effects. The Sequencer reads the user presets at start-up for this.

The sound belongs to the channel, so two synth tracks on one channel share the lower
track's sound, and the upper one shows `T1's` (or whichever track) in orange. Switching a
track to Synth moves it to its own channel (its track number) when another synth track has
its channel. The effects are shared by every track, and come from the preset chosen as
**Synth FX** on Project. Projects saved before this play every track with the old project
preset, as before.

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

**On the SD card.** Save to SD card asks for a name and writes the project, in the same
encoding as the slots (`seq/project_io.h`, version 5; 1 to 4 still load), to `/baymud/projects/<name>.mud`. It's written
to `~saving.tmp` first and renamed, so a card pulled halfway doesn't leave half a project.
Names keep letters, numbers, spaces, `-` and `_`, up to 24. Open from SD card lists the
folder in name order and opens one after a yes, checking the whole file before it touches
the project. `SeqBackend` has the four SD calls with defaults that fail, so a backend
without a card needs nothing. The SD card page's demo, `Bay Mud demo.mud`, is made by
`host/tools/make_demos.cpp` (`demos/` in the repo).

## LFO pages

LFO mode sends LFOs and envelopes to CCs on external gear, with no internal synth. It has
16 slots, and each sends one CC on its own channel.

| Page | What it does |
|---|---|
| 1 Slots | The 16 slots, 8 at a time, each with its CC, channel and a live value bar. Up and down pick a slot, left and right switch between the two sets of 8, Enter opens Edit, `m` turns a slot off or back on, `s` solos it, and Del clears it, after a yes |
| 2 Edit | The selected slot: source, device, channel, CC, polarity, low and high (or centre and depth), then the LFO, envelope or motion settings. Enter on Device or CC opens a list to pick from |
| 3 Scope | The selected slot's value over the last 6 seconds. Up and down change slot |
| 4 Clock | Tempo, clock source, sending clock, and which notes fire envelopes |
| 5 Project | Saving to the SD card, opening from it, and resetting every slot |
| 6 System | See below |

Space starts and stops, `t` taps the tempo, and `-` and `=` change it on Slots. `l` on
Slots loads a ready-made setup; see [Device presets](#device-presets). A slot `m` turns
back on is the LFO, envelope or motion slot it was. That's remembered until a restart, a reset or
opening a project; after that, or on an empty slot, it comes on as an LFO.
A cleared slot is off, on its own CC, channel 1 and MIDI out, and not soloed.

**Solo.** `s` solos the selected slot. While any slot is soloed, only soloed slots send, and
the others' CCs are dimmed; a running envelope on one of them goes to its low value, as when
muted. Several slots can be soloed at once, and a soloed slot's number is on a blue block.
Solo is saved with the slots, and in projects.

**Polarity**, on Edit, is Unipolar or Bipolar. Unipolar sweeps from Low to High, as before.
Bipolar swings either side of a **Centre** by a **Depth**: centre 64 with depth 20 goes from
44 to 84. A sweep that would go past 0 or 127 flattens there, and a negative depth turns it
upside down. Switching between the two keeps the same sweep, as near as it can, so only the
way it's set changes. It applies to envelopes and motion too: a bipolar envelope rests at
centre minus depth, and tilt rests at the centre.

**Motion** sends the board's tilt (X or Y) or how hard it's shaken, from low to high, level
in the middle. It runs whether or not the transport does, and sends only when the value
changes, so a board held still sends nothing.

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

**CC rate**, on the System page, limits how many CCs go out. Normal sends at most 4 every 2
ticks across all 16 slots, about 384 a second at 120 BPM, which a DIN cable handles
comfortably. With all 16 moving, each slot updates about 24 times a second. **Fast** doubles
that, for USB only. Only changed values count, so slow LFOs barely use any.

**Saving.** The slots in use are kept in flash and saved 5 seconds after the last edit. Save
to SD card, on Project, asks for a name and writes the whole rig to
`/baymud/lfos/<name>.lfo`: the 16 slots, their devices, the tempo, the clock source, **Notes
from** and **Send clock**. The CC rate is the board's, so it isn't in the file. Open from SD
card lists the folder and opens one after a yes, checking the whole file first. On the
internal clock the LFOs start moving as it opens; on an external clock that's running they
carry on in time, and otherwise they wait for Start. Reset all slots keeps the tempo and
clock, and the next save asks for a new name.

Names, and writing to a temporary file first, are as for the Sequencer's projects. The file
(`LfoMode::encodeRig`) is a header and then the slots in the sequencer's project format. The
working copy in flash is the same; one from 0.3.0 or before, the slots alone, still loads.

A project remembers each slot's device by name. When some aren't on this card, a message
says how many slots that is; they go to MIDI out and keep their CC. A slot that was
`blocked` when it was saved turns Off instead, and stays blocked until it gets another CC or
device, since without the chart nothing else would block it. Starting without the card keeps
blocked slots blocked the same way, but doesn't turn them Off. While a project opens, and at
start-up, no CC goes out until the charts have been read.

## Device presets

LFO mode knows the CCs of the gear it drives from charts on the SD card, in `/midi`. This
repo's `midi/` folder is ready to copy there, with 17 devices from Bay Mud's videos:

- **Pedals:** Hologram Microcosm; Chase Bliss Onward, Lost and Found, Brothers, Brothers
  '82 and Bad Mood.
- **Grooveboxes:** Synthstrom Deluge, Novation Circuit Rhythm, Woovebox.
- **Synths:** Fred's Lab Töörö, Arturia MicroFreak, Yamaha reface CP, Waldorf
  Streichfett, Dreadbox Nymphes, Studiologic Sledge, Korg volca keys, Modern Sounds Pluto.

| Folder | What it holds |
|---|---|
| `/midi/devices/<name>.csv` | A device's CC chart, in the [pencilresearch/midi](https://github.com/pencilresearch/midi) format. Any chart from there can be copied in unchanged, up to 32 |
| `/midi/setups/<name>.txt` | Ready-made setups for the device with the same name, optional |

**Picking.** The Edit page's **Device** row lists the text profiles and then every chart;
Enter opens the list. On a chart, Enter on **CC** lists its CCs by section, the way the
chart groups them, and picking one sets Low and High to its full range. `-` and `=` on the
CC row step through the chart's CCs. A CC with a few modes is tagged `step` and one with
two is tagged `sw`, and their Now, Low and High rows show the value's name, like
`96 Ambient`.

**Blocked CCs.** Some CCs do something once, or change a setting the device saves, so
sweeping them would do damage: Bad Mood's CC 56 resets it to factory settings on any
value. A CC is one of these when:
- its chart gives one meaning for every value (`0-127: Erase`);
- its name has save, erase, undo, copy, retrigger, overdub, stop, record, reset, factory,
  write, exit, menu, press, tap tempo or bank select as words;
- its notes say "Saved globally";
- or it's 120–127, the channel mode messages.

These never appear in the CC list and `-`/`=` skip them. A slot that ends up on one anyway,
from a typed number or a profile change, shows **blocked** and sends nothing on that CC and
channel. A slot on a chart that can't be read is blocked too.

**Setups.** `l` on Slots lists the selected slot's device's setups; with no device on the
slot, it lists the devices first. A setup fills one to four slots from the selected one on,
stopping at slot 16, and sets them to the device. Slots in use are only replaced after a
yes. A setups file looks like this:

```
channel = 2        # optional: the channel these slots send on

setup = Slow filter swell
lfo: cc = Cutoff, shape = sine, period = 4 bars, low = 20, high = 100
lfo: cc = Resonance, shape = triangle, period = 8 bars, low = 10, high = 60

setup = Swell on each note
env: cc = Mix, trigger = note, attack = 1/8, decay = 1/2, sustain = 40, release = 1 bar
```

- `cc` is a name from the chart, in any case, or a number. A name the chart repeats, like
  the Deluge's many Attacks, needs the number.
- LFO keys are `shape` (sine, triangle, ramp, saw, square, s&h, smooth), `period`, `phase`
  (percent) and `restart` (yes or no).
- Envelope keys are `trigger` (note, legato, bar), `oneshot`, `attack`, `decay`, `sustain`
  (percent) and `release`.
- Both take `low`, `high` and `channel`. Low and high default to the CC's range on the
  chart.
- Lengths are written as the Edit page shows them (`1/16`, `1/8T`, `2 bars`) and snap to
  the nearest one it offers.

Up to 8 setups per file. A line that can't be used, including one aimed at a blocked CC,
is skipped, and the splash names the file and line.

**Notes on the gear.**
- The Chase Bliss pedals listen on channel 2 by default, and their setups use it. They take
  MIDI on a TRS jack; the original Brothers needs a Chase Bliss Midibox.
- Brothers '82 has no official chart. Its chart is Brothers AM's, renamed to match a
  community chart that was checked on a pedal.
- Woovebox only takes cutoff (CC 74) from outside; its other CCs press its buttons.
- Pluto's manual lists the CCs it sends. Whether it responds to them is unchecked.
- On the Deluge, CCs reach whichever track MIDI Follow is following. On the Circuit
  Rhythm, they reach the track whose channel the slot sends on.

**Slots remember their device by name**, as a hash in LFO mode's settings, so adding or
removing a chart or profile doesn't move a slot to another device. Only LFO mode loads the
charts so far; the sequencer's tracks still use the text profiles alone.

The charts are CC BY-SA 4.0, credited in `midi/LICENSE.txt`.
`host/tools/fetch_devices.py` downloads the pencilresearch ones again, at a pinned commit.

## Synth profiles

A profile names a synth's CCs, so the Track and LFO pages show `74 Cutoff` instead of
`CC74`, and can set the channel the synth listens on. They're text files in `/profiles` on
the SD card, read at start-up. `profiles/example-gm-synth.txt` in this repo explains the
format. A file with a mistake still loads, and the splash says which file and line.

Profiles 0 and 1 are built in: **MIDI out**, and the internal **Synth**, which names CC 1
Vibrato, 64 Sustain and 74 Brightness. Files load after those, in name order, up to 16
text profiles in all, and in LFO mode the device charts come after them. Tracks and slots save the profile's number, so adding a file that sorts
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
| CC rate | Normal, or Fast for USB only: how many CCs the Sequencer's and LFO mode's modulators may send |
| Battery | Charge and voltage, or "charging" and the voltage |

Volume, brightness, the startup sound, the key wait, the CC rate, mode and USB role are
saved to NVS 2 seconds after the last change.
So is the Guitar Synth sound, so a learned pedal doesn't write flash on every move.

## Storage

| Where | What |
|---|---|
| NVS | Settings, the Guitar Synth sound, guitar setup and MIDI learn, and LFO mode's clock and input settings |
| `storage` partition, LittleFS at `/data` | User presets in `user_presets.bin` (version 2: whole sounds; version 1, factory presets and macros, still loads), the project in use in `project_working.bin`, save slots in `project1.bin` to `project8.bin`, and LFO slots in `lfo_working.bin` |
| microSD at `/sd` | Synth profiles in `/profiles`, device charts and setups in `/midi`, Sequencer projects in `/baymud/projects`, and LFO projects in `/baymud/lfos` |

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
- `synth/macros.h` turns a preset and its macros into the preset that plays.
- `synth/params.h` describes every setting of a preset, with its range; `synth/preset_io.h`
  writes presets as bytes (the user presets, projects) and as text (the SD card, the web
  editor).
  `Synth::updatePreset` takes an edit without cutting notes.
- `firmware/main/app`: start-up, engines, storage and `BoardSystem`. The UI hands the
  latest sound to the audio task through a slot guarded by a spinlock, so a fast run of
  edits can't lose the last one. The audio task publishes the string meters every 16ms.
- `ui::SeqMode` holds Sequencer mode's state and does its editing, through
  `ui::SeqBackend`. The sequencer task and the screens share a recursive mutex: the task
  holds it for each tick, and screens hold it while they read or change the project.
  Saving encodes the project under the lock and writes to flash after letting go of it.
- `ui::LfoMode` runs LFO mode on the same sequencer task and lock, with a project that has
  no steps: slot n is `mods[n % 4]` of track n / 4. They save in the project format, after a
  header.
  `ui/sd_projects.h` has the SD card list and the save questions both modes use.
  `Sequencer::gateOn` and `gateOff` let incoming notes fire envelopes without playing
  anything. `ui::ProfileLibrary` holds the built-in and SD profiles.
- `seq/project_io.h` saves a project field by field, with only the used steps, so a typical
  project is a few KB. Loading checks the whole file before it touches the project.
  `seq/recorder.h` places live notes on steps.
- `platform::Display::pushIndexed` sends the frame in strips of 8 rows, and skips strips
  that haven't changed. The UI redraws every 50ms on core 0, below the sequencer's
  priority.

## Device preset checks on the board

Copy `midi/` to the SD card as `/midi`, or fill it from the SD card page (`web/src/sd/`),
and start in LFO mode. The card's file names
need long-name support, which this build adds; an older build only sees 8.3 names.

- [ ] The splash shows no "MIDI" error, and the Edit page's Device list has all 17
  devices after MIDI out, Synth and any text profiles.
- [ ] On a Microcosm slot, Enter on CC lists sections with headers, and Erase, Save, Copy
  and Tap tempo aren't there. Picking Cutoff sets Low 0 and High 127.
- [ ] `-` and `=` on the CC row of a Bad Mood slot jump from 55 to 61, never landing on 56.
- [ ] Type a blocked CC through a text profile, then switch the slot to Bad Mood: the slot
  shows "blocked", and a MIDI monitor sees nothing on that CC.
- [ ] `l` on Slots, on a Microcosm slot, lists 4 setups. Loading "Slow filter swell" fills
  two slots, and a MIDI monitor shows CC 8 and 15 moving. Loading over them asks first.
- [ ] With the Microcosm itself: the filter swell is audible.
- [ ] Pluto: check whether it responds to CC 103 (Spread) at all.
- [ ] Woovebox: CC 74 moves its cutoff over its TRS port, set to In.
- [ ] Restart: each slot keeps its device. Then add a profile that sorts first in
  `/profiles`, restart, and the slots still show the same devices.
- [ ] Free heap on the Diagnostics page stays steady while opening the CC list a few times.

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
  4.3V. Switch it on while still plugged in: the bolt shows. (Measured 13 November 2026 on
  the Workshop Cardputer firmware, which shares this code: 4.15V with the switch off, from
  a Mac and from a Workshop Computer. That's under 4.3V and no higher than a full battery,
  so the plug doesn't show and the voltage alone can't tell the two apart.)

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

## Per-track synth sound checks on the board

- [ ] Three synth tracks on Glass Fog, Bell Tine (FM) and Glide Lead (Mono): each plays its
      own sound, and the Mono track glides without cutting the others.
- [ ] Six notes held across those tracks with Glass Fog: Diagnostics shows CPU peak under
      70% and no underruns.
- [ ] A track at Voices 1 steals only its own notes. Level 50% is clearly quieter.
- [ ] Changing Synth FX on Project changes the effects, not the tracks' sounds.
- [ ] A project saved by the previous build loads and sounds the same.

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
- [ ] Import a preset made in the web editor from the SD card: it plays, and sounds as it
      did in the browser. Import it again after changing it: it replaces the same slot.
- [ ] Export to SD card, open the file in the web editor: it sounds the same.
- [ ] A user preset from before this firmware still sounds as it did.
- [ ] On a track, pick a user preset as Sound, save the project to SD, delete the user
      preset, and open the project again: the track still plays it.
- [ ] Free heap and the CPU peak with a six-string custom preset.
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

With Workshop Cardputer on the board too, [cards.md](cards.md#two-firmware-checks-on-the-board)
has the checks for the mode menu's fourth row.
