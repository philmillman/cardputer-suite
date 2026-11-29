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

## IMU

A Bosch BMI270 (accelerometer and gyro) shares the I2C bus on G8 and G9 with the codec
and the keyboard controller. M5Stack's pin map gives it no interrupt line, so it's
polled.

- **Driver:** `platform/imu`. It probes 0x69, then 0x68, as M5Unified does. Then it sends
  the chip the 8KB config file that Bosch's Sensor API uploads at every start (BSD-3,
  `platform/src/bmi270_config.inl`, in flash). Accel is set to ±4g and gyro to ±1000
  degrees a second, both at 100Hz.
- **Polling:** `main/app/motion_task` reads it every 10ms, on core 0 at priority 8. Each
  read is a 12-byte burst, about 0.35ms of the bus. `motion::Tracker` (`components/motion`)
  turns the readings into tilt and shakes, and `motion::publish()` hands them to the audio
  and sequencer tasks without a lock.
- **Tilt** is gravity's direction, smoothed over about 60ms. It holds still while the
  board is jolted, and reaches ±1 at 40 degrees from level, with a 3 degree dead zone.
- **Level:** Enter on the System page's Motion row takes how the board is held now as
  level. It's kept in NVS, namespace `motion`.
- **A shake** is spin above 200 degrees a second or a jolt beyond 0.4g, growing to full
  strength 600 degrees a second or 1.2g further on. It counts once it passes half
  strength, and again only after it has dropped and 0.25s have passed.
- **Not checked on a board yet:** the axes. The driver assumes the chip's axes are the
  board's, in `kBoardAxes` in `imu.cpp`. The bring-up build's IMU line shows the raw
  accel: lying flat should read z +1, and tilting the right edge down and the top edge
  down should raise X and Y.

## Memory

The ESP32-S3FN8 has 8MB flash and no PSRAM, so all audio buffers use internal RAM (about
512KB, shared with everything else).

| Object | Size |
|---|---|
| `Synth`, including effects | 132KB |
| `seq::Project` | 27KB |
| `seq::Sequencer` | 6KB |
| Whole `bringup` image, static RAM | 199KB of 328KB |

The whole-image figure includes both modes, but only one will run at a time in the real app.

To cut memory use, shorten `Effects::kDelayCapacity` first: it costs 96KB for 0.75s.

## Audio

ES8311 codec on I2S, running at 32kHz. It has one DAC and the schematic feeds that signal to
both sides of the jack, so output is mono. Plugging into the 3.5mm jack disables the speaker
amp.

There's no MCLK wire. The codec derives its clock from BCLK, which is why I2S has to start
before the codec is configured. The register values come from M5Unified.
