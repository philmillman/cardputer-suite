# Bring-up checklist

For when the Cardputer-ADV arrives. These cover milestones 2 and 3.

The bring-up firmware has never run on real hardware, so expect some of this to need fixes.
Each driver reports failures on screen rather than stopping, so one bad part shouldn't hide
the others.

## Flashing

This replaces the stock firmware. M5Burner lists the official Cardputer-ADV image, and a
full 8MB backup of one board's stock flash is in `backups/`, which git ignores. To restore
it, run this from `firmware/`, with that board in download mode:

```bash
pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 write_flash 0 ../backups/factory-cardputer-adv-70af09df2960.bin
```

A board running the stock firmware or a `diag` build can be flashed with no buttons, since
esptool resets it through USB. Otherwise use download mode:

1. Turn the side switch off, then unplug USB. The switch only connects the battery, so
   with USB in, the board keeps running whichever way it's set.
2. Hold the G0 button and plug USB back in. Let go after a second. The screen stays dark.
3. From `firmware/`, run:

```bash
pio run -e bringup -t upload
```

4. Unplug and replug USB without touching G0, to start the new firmware.

Each upload writes the bootloader and the partition table along with the firmware, so a
board flashed before the two app slots came in (15 November 2026) gets the new table from
its first upload of any build. The settings (`nvs`) and the presets and projects
(`storage`) are at the same place in both tables, and the upload doesn't write either, so
they survive the change. Which slot each build goes in, and which one starts, is in
[cards.md](cards.md#two-firmwares-on-one-board).

Once it's running, **Fn+b** jumps to the flasher without holding G0. The upload then works
with no buttons or replugs, and the board restarts into the new firmware by itself.

To read logs from a `bringup` build:

```bash
pio device monitor
```

`release` builds have no serial port, so they always need the flasher for updates.

**If a build keeps restarting**, flash the `diag` build instead. It leaves out USB MIDI, so the
chip's own USB serial port stays up for logs and crash reports. It stops on a crash instead
of restarting, and can be reflashed without G0. Every build also shows on screen why it last
restarted, and how far it got.

```bash
pio run -e diag -t upload
```

Don't open the `diag` serial port with a tool that raises DTR or RTS. On this port those
lines restart the chip into download mode. `pio device monitor` is set up not to.

## First run, 2026-11-06

- The first bring-up build crashed at every start, from an audio task stack overflow. The
  factory preset table needed 12.5KB of stack to build on a 6KB task. Fixed: it now builds
  in place, using 272 bytes.
- Now stable, with zero underruns. The status page shows each task's free stack. The audio
  task's lowest is about 4.8KB of 6KB, and the sequencer's about 3.4KB of 4KB.
- Enumerates as "Cardputer Mud", with a MIDI port and a log port (`/dev/cu.usbmodem00011`).
  It took about 10 seconds before it was ready the first time.
- A three-note chord from the Mac reached the synth. With Tidal Strings, the CPU average
  went from 7% to 18%, with a 40% peak.
- Fn+b first restarted into a flasher that the Mac couldn't see. The USB MIDI driver routes
  the chip's USB port away from its own serial port, and that setting survives a restart.
  Fixed: Fn+b now routes it back first.

**Six voices held, on every preset.** Each row is the highest value seen over a few
seconds. The 70% limit leaves room for the UI and MIDI handling.

| Preset | Average | Peak |
|---|---|---|
| Glass Fog | 26% | 58% |
| Slow Whale, Mud Bloom | 25% | 49% |
| Tine EP | 23% | 47% |
| Tidal Strings, Six Synths, String Tower | 24-25% | 46% |
| Solina Dust | 25% | 45% |
| Orbit Choir | 25% | 43% |
| Glide Lead, Fat Unison | 19-23% | 41% |
| Bell Tine, Round Bass | 18-22% | 40% |
| Acid Rail | 19% | 38% |
| Clean Keys | 17% | 37% |
| Wurly Bark | 20% | 33% |

With nothing playing, the effects use 7%. Underruns stayed at 0 throughout, and the audio
task never had less than 4.8KB of stack free.

**Demo pattern clock**, measured on the Mac over 20 seconds at 120 BPM:

- Average interval 20.832ms, against 20.833ms, so 120.01 BPM.
- The spacing varied by 0.35ms on average, and the worst single clock was off by 1.3ms.
  USB polls once a millisecond, so this includes delay on the way to the Mac, not just
  timing on the Cardputer.
- 1.2ms of drift over 20 seconds, about 60 parts per million, which is normal crystal
  tolerance.
- 121 note-ons and 121 note-offs, with none left stuck. The first note came 0.35ms after
  Start.

**For the real UI:** the text is sharp, but it sits right against the screen edges. Leave a
margin around it.

## Bring-up keys

Plain keys play notes, in a piano layout starting from `a` (C4). Hold Fn for test commands:

| Keys | Test |
|---|---|
| Fn+t | 440Hz test tone on and off |
| Fn+p | Next synth preset |
| Fn+v | Hold six voices, for the CPU test |
| Fn+x | Panic: silence everything |
| Fn+q | Start or stop the demo pattern over USB MIDI |
| Fn+m | Send one test note out of USB and DIN |
| Fn+c | microSD write and read test |
| Fn+[ and Fn+] | Output volume |
| Fn+b | Jump to the flasher |
| Fn+h | Restart as a USB host, or back to a USB device |

## Board bring-up

- [x] The screen shows the status page the right way up, with clean text.
- [x] Every key: press each one and check the row and column on screen.
- [x] Fn+t gives a clean tone at the 3.5mm jack with no dropouts, and `Underruns` stays at 0.
- [x] Left and right match on the jack. The schematic says they should, as the codec is mono.
- [ ] Fn+c reports the card's size. Not tested yet, as no card was in. With no card it
      reports that correctly.
- [x] The Mac lists "Cardputer Mud" as a MIDI device, and Fn+m reaches it.
- [x] Notes sent from the Mac play the synth.
- [x] Six-voice load: Fn+v, then Fn+p through the presets. `CPU peak` needs to stay under 70%.
- [x] Fn+q sends a steady clock and notes. Check its timing on a MIDI monitor.
- [x] Recovery: the G0 steps above work from a build that keeps restarting.
- [x] Fn+b reaches the flasher, and the upload restarts the board, with no buttons.
- [ ] Measure USB-to-audio latency. The target is under 10ms. Output buffering alone is up to
      6ms, which `AudioOut::kDmaBlocks` controls.

## H4MIDI routing test

This decides the guitar connection, so do it early. You'll need the H4MIDI, a small USB hub,
a USB power meter and any class-compliant USB MIDI controller to stand in for the TriplePlay.

First check that your unit is the WC model, since the notes below come from the WC manual.
Use the `release` build for this test, so the Cardputer appears as a plain MIDI device.

**On the Mac, USB-C Port 3 is the one that reaches USB-A.** The H4MIDI shows up as
`H4MIDI-WC Port 1` to `Port 4`. With default routes, only notes sent to Port 3 reached a
Cardputer on USB-A. Ports 1, 2 and 4 didn't. Send the simulator to Port 3.

### First run, 2026-11-08

Unit is a WC. Mac on H4MIDI USB-C, and the Cardputer on USB-A with no hub and the `bringup`
build. The Cardputer ran from the H4MIDI's USB-A power with its battery switch off, and
didn't restart.

- All four simulator scenarios played on Port 3, 323 events, with the audio complete:
  `strum_mono`, `riff_with_bends`, `poly_chords` and `glitchy_mono`.
- Fn+m reached the Mac through the H4MIDI. Five presses gave five clean note-on and note-off
  pairs, middle C at velocity 100, 150ms apart, with nothing missing or extra.

The simulator was played from a `dump` file by a small CoreMIDI player, because `mido`
isn't installed on this Mac.

- [ ] Default routes: the Cardputer on USB-A reaches DIN out 1 and 2, and USB-C out.
      USB-C out works, see above. DIN out isn't checked.
- [ ] Both devices enumerate on the hub.
- [ ] In HxMIDI Tools, route USB-A In 1 to USB-A Out 2, and USB-A In 2 to USB-A Out 1.
- [ ] Controller notes reach the Cardputer through that route.
- [ ] Power cycle several times, with the devices plugged in both orders. Notes must still
      arrive. A forum user reports ports swapping, which the two-way route should survive.
- [x] Mac to H4MIDI USB-C to USB-A Out, with `tripleplay_sim.py play`, as a full simulated run.
      Port 3, see above.
- [ ] Note total current on the hub with the Cardputer charging. The USB-A limit is 1A.

**If routing fails:** fall back to DIN. H4MIDI DIN out into an M5 Unit MIDI on Grove, with
the Grove switch set to `+5VOUT`. It uses the default routes with no hub.

## USB host mode test

This could replace both the H4MIDI hub route and DIN for the guitar: the TriplePlay plugs
straight into the Cardputer. The ESP32-S3 can be a USB host.

**Status:** works with two MIDI devices, see the first run below. Power is the open
question. The schematic reading in `docs/hardware.md` said the Cardputer can't put 5V on
its USB-C port, but it powered an H4MIDI there.

### First run, 2026-11-08

On battery, with nothing else connected:

- **H4MIDI-WC,** plugged straight into the Cardputer's USB-C, and through a plain OTG
  adapter with a USB-A to USB-C cable in either direction. The H4MIDI powered up, and `Dev`
  showed `7104:2100 H4MIDI-WC`. The H4MIDI has no other power source, so the Cardputer is
  supplying some. The voltage isn't measured yet.
- **minichord,** running the keyandcableco firmware, through the same OTG adapter. First
  `Dev none`, then after the fix below it showed `minichord`, and its notes played the synth.

**Fixed: devices with a large configuration descriptor were rejected.** The minichord
presents USB audio, MIDI and serial together, so its configuration descriptor is about 370
bytes. ESP-IDF rejects a device during enumeration when that's bigger than
`CONFIG_USB_HOST_CONTROL_TRANSFER_MAX_SIZE`, default 256, before the driver hears about it,
so it looked like no device at all. It's now 1024 in `sdkconfig.defaults`. A TriplePlay or
any other composite USB device could have hit the same limit.

**Still to check:** the voltage and current on the Cardputer's USB-C in host mode, with a
USB meter. It tells us which devices it can power, and whether the TriplePlay would need a
powered hub. Skipped for now, since there's no meter to hand.

**How it works.** Fn+h restarts the board in the other USB role. A power-on always starts
as a USB device, so the board can't get stuck where a computer can't see it. In host mode:

- Notes from the device play the synth, the same as notes from the Mac do in device mode.
- Fn+m and the demo pattern (Fn+q) send to the device, so a USB synth can be driven too.
- The status page shows the device's IDs and name, packets in and out, and errors.
- There's no log port, since USB is busy being the host. Fn+b still reaches the flasher.
- It takes the first device with a MIDI interface, directly or through a hub. A hub, or a
  device that isn't MIDI, is skipped.

**Ways to power the device.** The Cardputer itself powered an H4MIDI, see above, so try
it with nothing first. If a device doesn't power up, these remain, each untested:

1. **Powered hub** between the Cardputer and the controller. Strictly, a hub waits for 5V
   from its host before it connects, and the Cardputer can't supply that. Many hubs don't
   check, so try several.
2. **Powered USB-C OTG adapter**, the kind sold for phones with a charging input. It puts
   5V on the cable, which powers the device and charges the Cardputer at the same time. That
   is electrically the same as charging, so it's safe. Some may not pass power, because
   the Cardputer presents itself to the adapter as a device, not a host.
3. **The Grove adapter** in `docs/hardware.md`, which runs from the Cardputer's battery.

**Steps:**

- [x] Fn+h. The top line reads `BRINGUP USB HOST --` and the next reads `Dev none`.
- [x] Connect a USB MIDI controller using one of the power options. `Dev` shows its IDs and
      name, and the top line shows `MIDI`. H4MIDI and minichord, on a plain OTG adapter.
- [x] Play it. The synth plays, and `Host in` counts up. minichord.
- [x] Fn+m. A synth on the other end gets middle C. The minichord played Fn+m and the Fn+q
      demo pattern.
- [x] Unplug and replug the controller several times. It comes back each time, with no
      restart. minichord.
- [x] Note which hub or adapter worked. That's the part of the kit to send Bay Mud. A plain
      USB-C OTG adapter, with no external power.
- [ ] With a real TriplePlay, if you can borrow one: its current draw, and whether it
      enumerates from the chosen power option.

### 8mu config probe, 2026-12-16

A first look at editing a Music Thing Modular 8mu from the Cardputer, before adding it to
Workshop Cardputer. The bring-up build asks the 8mu for its configuration over USB and shows
the reply. It only reads: it doesn't write, change banks or touch the 8mu's settings.

- [ ] Flash `bringup`: `pio run -e bringup -t upload`. It goes in the factory slot, where Bay
      Mud lives, so flash `app` again afterwards.
- [ ] Fn+h, then connect the 8mu with one of the power options above.

What the `8mu` line means:

| Line | Meaning |
|---|---|
| `8mu waiting: req 0 sysex 0` | No MIDI device has replied yet |
| `8mu waiting: req 3 sysex 0` | A MIDI device is connected, but nothing came back |
| `8mu waiting: req 3 sysex 1` | SysEx arrived, but it wasn't a config reply |
| `8mu v1 1.5.2 bank 1 cfg 122B` | It replied; the config is readable |
| `8mu v1 1.4.0: need firmware 1.5+` | The 16n/8mu editor protocol needs 1.5.0 or newer |

The `Dev` line above it shows the VID, PID and product name the Cardputer found, and
`Host in` counts the USB packets received. If `Dev` says `none`, it's power or the cable. If
the device appears but `sysex` stays at 0, it's the request or the device's firmware.

The probe uses the first MIDI interface on the port, the same choice `platform/usb_midi_host`
already makes. It doesn't yet share the USB port with the Workshop Computer's boot ROM:
Workshop Cardputer runs one host driver or the other, so that's the next firmware change.

## Unknowns only a real TriplePlay can answer

We don't have one, so these stay open until one is available, or sooner if you can borrow one:

- Which channel carries which string, and the base channel.
- The bend range. It's set to 12 semitones for now, as an unconfirmed guess.
- Whether it works from a hub on the H4MIDI, and its current draw.
- How much glitch filtering real playing needs. Hold-off starts disabled to avoid latency.
