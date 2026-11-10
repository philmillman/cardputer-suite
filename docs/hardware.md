# Cardputer-ADV hardware notes

Read from M5Stack's schematics, not yet measured on a real board:

- [Cardputer-Adv v1.0](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1178/Sch_M5CardputerAdv_v1.0_2025_06_20_17_19_58.pdf)
- [Stamp-S3 v0.3.3](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1150/Sch_StampS3_v0.3.3.pdf)

M5's docs also note a battery change in July 2026, so a newer board may differ from
these schematics. Check before relying on any of this.

## Power

```
USB-C VBUS ── 1A fuse ── +5VIN ──┬── TP4057 charger ── battery
                                 ├── SS34 diode ── VBAT_OUT
                                 └── CN809J: turns the battery switch off when +5VIN is present

Battery ── switch (Q1) ── VBAT_OUT ──┬── SY7088 boost ── SS34 diode ── +5VOUT
                                     └── SY8089 ── +3.3V

Grove 5V ── side switch ──┬── +5VOUT  (Cardputer powers the Grove device)
                          └── +5VIN   (Grove device powers the Cardputer)
```

- **USB-C can't supply 5V on battery,** going by this schematic: nothing connects `+5VOUT`
  to USB-C VBUS. **But on a real board it does supply some.** In host mode on battery, it
  powered an H4MIDI-WC through its USB-C port, see "USB host mode test" in
  `docs/bringup.md`. Either this reading is wrong or the board differs from the schematic.
  Voltage and current aren't measured yet.
- **USB-C identifies as a power receiver.** CC1 and CC2 each have a 5.1k pull-down.
- **Never connect `+5VOUT` to `+5VIN`.** The CN809J would switch off the battery, which
  stops the boost converter, so the power would likely cycle on and off.
- **With the Grove switch on `+5VIN`, Grove and USB-C VBUS are connected.** Don't plug a
  5V Grove supply and a USB power source in together.
- **Charging current** is about 300mA, estimated from the 3.3k `PROG` resistor (R5). This
  counts towards the H4MIDI's 1A USB-A limit.

## USB

The ESP32-S3 has one USB port, shared by flashing, logging and MIDI. The firmware normally
runs as a USB MIDI device, connected to a host: the H4MIDI's USB-A port, a Deluge, or a
computer.

The port can also be a USB host, and Fn+h switches the bring-up build to that. It has
worked with an H4MIDI and a minichord, both on a plain OTG adapter. The H4MIDI ran from the
Cardputer's power. How much it can power isn't measured yet. See "USB host mode test" in
`docs/bringup.md`.

MIDI builds take over the port. Fn+b gets back to the flasher, or hold G0 at boot.

The default UART console can't be used: GPIO43 is the codec's word clock and GPIO44 drives
the IR LED. `bringup` builds log over a USB serial port instead, and `release` builds don't
log at all.

The USB IDs are Espressif's shared development VID and PID. A public release should apply
for its own PID.

## Future USB host adapter

One way to power a device in host mode from the Cardputer's own battery. A powered hub or
OTG adapter may make it unnecessary, and the cap in `docs/addon-design.md` is the longer-term
option. It's a design sketch that hasn't been built:

```
Cardputer USB-C ── D+ and D- only, VBUS not connected ──┐
                                                        ├── adapter ── USB-C ── TriplePlay
Cardputer Grove, switch on +5VOUT ── 5V and GND ────────┘
                                     56k CC pull-up, ~500mA fuse
```

Leaving the Cardputer's VBUS unconnected keeps `+5VIN` low, so the battery stays connected.

Open questions: the TriplePlay's current draw isn't published, and the SY7088's output
limit on this board isn't known. Measure both before building it.

The host driver is `platform/usb_midi_host`, which reads and sends MIDI. M5Liven's
`src/transport/UsbMidiSource.cpp` (MIT) was the reference for its structure.

## Memory

The ESP32-S3FN8 has 8MB flash and no PSRAM, so all audio buffers use internal RAM (about
512KB, shared with everything else).

| Object | Size |
|---|---|
| `Synth`, including effects | 85KB |
| `seq::Project` | 27KB |
| `seq::Sequencer` | 6KB |
| Whole `bringup` image, static RAM | 199KB of 328KB |

The whole-image figure includes both modes, but only one will run at a time in the real app.

The delay line is 16-bit to make room for Bluetooth: 48KB for 0.75s. With Bluetooth in the
build, the S3's BLE controller also reserves a block of DRAM, and NimBLE takes its buffers
from the heap only once Bluetooth MIDI is turned on. To cut memory use further, shorten
`Effects::kDelayCapacity` first.

## Audio

ES8311 codec on I2S, running at 32kHz. It has one DAC and the schematic feeds that signal to
both sides of the jack, so output is mono. Plugging into the 3.5mm jack disables the speaker
amp.

There's no MCLK wire. The codec derives its clock from BCLK, which is why I2S has to start
before the codec is configured. The register values come from M5Unified.
