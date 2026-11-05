# Bring-up checklist

For when the Cardputer-ADV arrives. These cover milestones 2 and 3.

The bring-up firmware has never run on real hardware, so expect some of this to need fixes.
Each driver reports failures on screen rather than stopping, so one bad part shouldn't hide
the others.

## Flashing

This replaces the stock firmware, so first make sure you can restore it: M5Burner lists the
official Cardputer-ADV image.

1. Turn the Cardputer off with the side switch.
2. Hold the G0 button and connect USB to the Mac. This starts the chip's built-in flasher.
3. From `firmware/`, run:

```bash
pio run -e bringup -t upload
```

4. Turn the power off and on, or press reset, to start the new firmware.

Once it's running, **Fn+b** should jump to the flasher without holding G0. That shortcut is
untested, so fall back to the G0 steps if the upload can't find the port.

To read logs from a `bringup` build:

```bash
pio device monitor
```

`release` builds have no serial port, so they always need the flasher for updates.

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

## Board bring-up

- [ ] The screen shows the status page the right way up, with clean text.
- [ ] Every key: press each one and check the row and column on screen.
- [ ] Fn+t gives a clean tone at the 3.5mm jack with no dropouts, and `Underruns` stays at 0.
- [ ] Left and right match on the jack. The schematic says they should, as the codec is mono.
- [ ] Fn+c reports the card's size.
- [ ] The Mac lists "Cardputer Mud" in Audio MIDI Setup, and Fn+m reaches a MIDI monitor.
- [ ] Notes sent from the Mac play the synth, and `USB in` counts up.
- [ ] Six-voice load: Fn+v, then Fn+p through the presets. `CPU peak` needs to stay under 70%.
      Solina Dust was the most expensive on the desktop, but the device may differ.
- [ ] Fn+q sends a steady clock and notes. Check its timing on a MIDI monitor.
- [ ] Recovery: the G0 steps above still work from a running MIDI build.
- [ ] Measure USB-to-audio latency. The target is under 10ms. Output buffering alone is up to
      6ms, which `AudioOut::kDmaBlocks` controls.

## H4MIDI routing test

This decides the guitar connection, so do it early. You'll need the H4MIDI, a small USB hub,
a USB power meter and any class-compliant USB MIDI controller to stand in for the TriplePlay.

First check that your unit is the WC model, since the notes below come from the WC manual.
Use the `release` build for this test, so the Cardputer appears as a plain MIDI device.

- [ ] Default routes: the Cardputer on USB-A reaches DIN out 1 and 2, and USB-C out.
- [ ] Both devices enumerate on the hub.
- [ ] In HxMIDI Tools, route USB-A In 1 to USB-A Out 2, and USB-A In 2 to USB-A Out 1.
- [ ] Controller notes reach the Cardputer through that route.
- [ ] Power cycle several times, with the devices plugged in both orders. Notes must still
      arrive. A forum user reports ports swapping, which the two-way route should survive.
- [ ] Mac to H4MIDI USB-C to USB-A Out, with `tripleplay_sim.py play`, as a full simulated run.
- [ ] Note total current on the hub with the Cardputer charging. The USB-A limit is 1A.

**If routing fails:** fall back to DIN. H4MIDI DIN out into an M5 Unit MIDI on Grove, with
the Grove switch set to `+5VOUT`. It uses the default routes with no hub.

## Unknowns only a real TriplePlay can answer

We don't have one, so these stay open until one is available, or sooner if you can borrow one:

- Which channel carries which string, and the base channel.
- The bend range. It's set to 12 semitones for now, as an unconfirmed guess.
- Whether it works from a hub on the H4MIDI, and its current draw.
- How much glitch filtering real playing needs. Hold-off starts disabled to avoid latency.
