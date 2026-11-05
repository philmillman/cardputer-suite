# MIDI cap: design

A cap for the Cardputer-ADV, the same shape as M5Stack's Cap LoRa-1262, that lets it power
and read a Fishman TriplePlay Express directly, with TRS MIDI in and out. No H4MIDI or hub
needed, so it can work away from a table. This replaces plan milestone 7.

**Timing: this is a follow-up, after the surprise.** The firmware gets handed over first, using
the H4MIDI or DIN routes. The cap comes later, when a real TriplePlay is available to test with
and Bay Mud can be asked how they'd use it.

**Status: design only.** Nothing here has been built or measured, and PCB layout hasn't started.
No TriplePlay was available while writing this, so anything about one is still unverified.

**How sure each fact is:**

| Label | Meaning |
|---|---|
| **Read** | Read from an M5 schematic, drawing, 3D model or photo, not measured on a board |
| **Datasheet** | From the part's datasheet, not tested on this design |
| **Calc** | Calculated here from Read and Datasheet values |
| **Estimate** | A judgement or assumed value, which could be well off |
| **Unknown** | Nobody has published it. Section 11 says how to find out |

## 1. Summary of recommendations

| Decision | Recommendation |
|---|---|
| USB host | **MAX3421E on the EXT SPI bus** |
| Power | **Cardputer's internal battery, through `+5VOUT`.** No battery on the cap |
| Longer sessions | A USB power bank in the Cardputer's USB-C port, with no change to the cap |
| MIDI in | **TLP2391 opto.** It has two LEDs back to back, so type A and B both work with no switch |
| MIDI out | **5V drive with 220Ω resistors, and A/B chosen in firmware** |
| Shape | **Cap LoRa-1262 outline:** 84 x 24 x 15.3mm, two M2 x 4 screws |

**Expected runtime is about 3.7 hours** with a 1500mAh battery, if the TriplePlay draws
100mA. That current is a guess (section 5).

**Test a real TriplePlay before anything else.** Its current draw and USB descriptors are
both unknown, and either could change this design. That test is cheap and comes first in
section 11, before any money goes on boards.

## 2. Findings that shaped the design

**Header pinout is settled (Read).** The three numberings in M5's documents look like they
disagree, but they all describe the same physical layout. M5's label on the Cardputer's
rear shows it directly:

```
Row A:   G3     G4    G6     G40   G14   G39   G5
Row B:   5VIN   GND   5VOUT  G8    G9    G13   G15
```

| Signal | Cardputer schematic (P3) | Cap schematic (P1) | Docs page |
|---|---|---|---|
| G3 RESET | 1 | 8 | 1 |
| G4 INT | 2 | 9 | 3 |
| G6 BUSY | 3 | 10 | 5 |
| G40 SCK | 4 | 11 | 7 |
| G14 MOSI | 5 | 12 | 9 |
| G39 MISO | 6 | 13 | 11 |
| G5 CS | 7 | 14 | 13 |
| G15 | 8 | 1 | 14 |
| G13 | 9 | 2 | 12 |
| G9 SCL | 10 | 3 | 10 |
| G8 SDA | 11 | 4 | 8 |
| 5VOUT | 12 | 5 | 6 |
| GND | 13 | 6 | 4 |
| 5VIN | 14 | 7 | 2 |

Use signal names rather than pin numbers on the cap's schematic, to avoid mixing these up.

The 1262 schematic labels SDA and SCL with different GPIOs (they look like G0 and G1) from
the Cardputer schematic and M5's label (G8 and G9). This design leaves both pins
unconnected, so it doesn't matter here.

**The Cap LoRa-1262 is a good precedent (Read).** It takes all its power from `+5VOUT`,
leaves `+5VIN` unconnected, makes its own 3.3V, and M5 publishes 163.4mA at 5V for it while
transmitting. So M5 already expects about that much from `+5VOUT`, at least in bursts. This
design expects about 128mA, though continuously.

**`+5VOUT` is about 4.9V (Calc).** R4 and R6 set the SY7088 to 1.2 x (1 + 75k/22k) = 5.29V,
and then the SS34 diode drops some of it. At the USB connector, after the load switch, that
leaves about 4.9V at 150mA and about 4.77V at 500mA, assuming a 0.35 to 0.45V diode drop.
The USB 2.0 host-port minimum is 4.75V (recalled), so a real 500mA load would have almost no margin.

**The boost converter probably isn't the first limit (Calc, from a preliminary document).**
Silergy's preliminary note gives a 3A peak current limit. With the 1.5µH inductor and an
assumed 87% efficiency, that works out to about 1.3 to 1.4A out at 3.0 to 3.3V in. The
inductor, diode and board could all limit it sooner, so treat this as an upper bound.

**Battery path sag probably is the first limit (Estimate).** The 3.3V rail comes straight
from `VBAT_OUT` through the SY8089 buck, so it can't stay at 3.3V once `VBAT_OUT` drops near
that. Between the cell and `VBAT_OUT` are the cell's own resistance, its protection circuit
and three LP3218 P-FETs. Assuming 0.25 to 0.45Ω in total:

| Cell voltage | Cap draw at 5V | `VBAT_OUT` |
|---|---|---|
| 3.7V | 128mA | 3.54 to 3.61V |
| 3.5V | 128mA | 3.33 to 3.41V |
| 3.7V | 278mA | 3.41 to 3.55V |
| 3.5V | 278mA | 3.19 to 3.34V |
| 3.7V | 565mA, with 0.8W Cardputer | 3.08 to 3.39V |
| 3.5V | 565mA, with 0.8W Cardputer | 2.83 to 3.17V |

So a device really drawing 500mA would likely brown out the Cardputer on a part-charged
battery. **The cap can't promise a full 500mA from battery.** It limits current and reports
faults instead, and this has to be measured (section 11).

**The TriplePlay's power-on state is stored on the controller (Fishman's Utility manual).**
It starts in "Basic Mode", using whichever settings were last saved with the TriplePlay
Utility app, and the manual lists the Express as compatible. The cap therefore can't assume
per-string mode. Bay Mud's unit stays in whatever mode it was last set to:

- **Multi-Channel (Mono) Mode:** channels 1 to 6, one per string, with per-string bends.
- **Single Channel (Poly) Mode:** all strings on channel 1.

The firmware's automatic mode detection matters more than expected, and the handover guide
should explain how to set Multi-Channel Mode. This applies to the H4MIDI and DIN routes too, so
it's needed for the surprise itself, not just the cap.

**Bay Mud's cable should fit (Fishman).** The Express comes with a USB-C cable and a USB-C to
USB-A adapter, so a USB-C socket on the cap accepts the cable already in the box.

## 3. How USB host gets onto the cap

G19 and G20 only go to the Stamp's USB-C connector (Read), so there are three real options.

| | 1. MAX3421E on SPI | 2. Second MCU (RP2040) over UART | 3. Jumper to Cardputer USB-C |
|---|---|---|---|
| **Added latency** (Estimate) | About 1 to 1.5ms. Stalls during SD use | About 1 to 2ms, plus the UART link. SD use has no effect | About 1ms. SD use has no effect |
| **Total power at 100mA device** (Calc) | 1.28W, 3.7h | About 1.30W, 3.6h (RP2040 current estimated) | 1.14W, 4.1h |
| **Parts cost** (Estimate) | $9 to $19 for the chip | About $2 for chip, flash and crystal | Under $1, plus a custom jumper |
| **Availability** | Active part, stock varies, one listing shows 13 weeks | Good | Good |
| **Board space** | 5 x 5mm QFN, crystal, few passives | 7 x 7mm QFN, flash, crystal, more passives | Almost nothing, but a bulky cable outside the case |
| **Firmware effort** | Medium: one image, but needs TinyUSB host added | Medium: two images and an update path | Low to medium: M5Liven is a reference |
| **Device compatibility** | Good evidence, MIDI not verified on this chip | Good evidence, with one known hardware problem | Good evidence on ESP32-S3 |
| **USB-C port stays free** | **Yes** | **Yes** | **No** |

### Option 1: MAX3421E on SPI (recommended)

**M5's Module USB v1.2 uses this chip,** and its schematic is a working reference
(Read): 12MHz crystal with 18pF caps, 33Ω in series on D+ and D-, VCC and VL on 3.3V.
That module has no VBUS switching or current limit, which this design needs to add.

**Bandwidth is fine.** It's a full-speed host with an SPI interface rated to 26MHz
(Datasheet). TinyUSB's own ESP32-S3 board setup runs it at 20MHz, and MIDI is a tiny fraction
of that.

**Contention with microSD is the real drawback:**

- The display is on SPI3, so it isn't affected. The microSD shares SPI2.
- ESP-IDF's `sdspi_host.c` (Read from the 5.4 source used here) holds the bus for a whole SD
  command, including while it waits for the card to finish. So **USB MIDI input pauses during
  SD writes.** How long depends on the card and isn't known yet, but a slow card could take
  hundreds of milliseconds (Estimate).
- The chip keeps sending USB frames on its own (Datasheet), so the TriplePlay shouldn't
  disconnect during a pause. Notes would queue in the TriplePlay and arrive late.
- **Firmware has to keep SD access out of performance.** Load patches on selection, save
  sequencer projects when stopped. That already suits the plan, since the Guitar Synth reads
  microSD only when changing patches.

**CPU load is modest (Estimate).** Polling every 1ms at about four register accesses each
should take about 3 to 15% of core 0, depending on how fast each SPI call is. Audio runs on
core 1, so it isn't directly affected. This needs measuring.

**Driver maturity is good, with gaps (Read from the TinyUSB 0.21 source already in this
project):**

- `hcd_max3421.c` and `midi_host.c` both exist, and TinyUSB's ESP32-S3 board files have
  MAX3421 support. An Adafruit example for its MAX3421E FeatherWing lists ESP32-S3 as tested.
- I found no report of MIDI host running on a MAX3421E on an ESP32-S3. Each piece is
  separately proven, but not the combination.
- `midi_host.c` handles one MIDI device with **at most one IN and one OUT endpoint,** and
  fails to enumerate anything more. That's the main risk if the TriplePlay's layout is unusual.
- It does skip Audio Control and Audio Streaming interfaces, so a composite audio and MIDI
  device should work. Other interfaces are for other drivers, and TinyUSB ignores them.
- The driver doesn't work around the chip's Host OUT errata. A driver comment says it only
  affects revisions 1 and 2 (`0x01`, `0x12`), and the datasheet used here shows `0x13`, so
  firmware should report the revision. It only matters for sending to a USB device, which
  reading a TriplePlay doesn't need.
- TinyUSB's board file controls CS by hand on an unlocked bus, which isn't safe when sharing
  with the SD card. Section 9 has the fix.

**If that driver fails:** a small dedicated host driver is a realistic fallback for a single
known device, at about 500 lines (Estimate), since the chip handles USB timing itself.

### Option 2: RP2040 as the USB host

**Its main advantage is isolation.** It needs only a UART link, leaves SPI alone, and could
also run TRS MIDI, so SD writes wouldn't delay guitar input at all.

**Against it:**

- **Two firmware images.** Every later fix to USB handling would mean updating the RP2040 too.
  The ESP32-S3 can update from microSD, but the RP2040 would need its own loader or pads for a
  debug probe.
- **A known hardware problem.** The `usb_midi_host` README describes an apparent bug in the
  RP2040's USB controller that blocks the Arturia Beatstep Pro, and warns other MIDI hardware
  may have the same problem. The workaround, Pico-PIO-USB, needs a clock at a multiple of
  120MHz and takes a lot of CPU, so it costs more power.
- **The same TinyUSB limit.** It uses the same driver, so it has the same endpoint limit.
- **More to go wrong.** More parts, and a link between two chips to debug.

**This is the fallback** if prototype testing finds SD contention or the MAX3421E unusable.

### Option 3: Jumper to the Cardputer's USB-C port

**It's the simplest electrically, and it's the lowest power.** ESP-IDF's host stack is proven
on this chip, and M5Liven already reads MIDI this way.

**Against it:**

- **The only USB port is taken.** While it's connected, there's no USB MIDI to a computer or
  H4MIDI, no flashing, no logging and no charging.
- **Charging would need more parts.** The cap would need its own USB-C input feeding `+5VIN`.
- **Host and device mode conflict.** The firmware would have to choose a role, and the current
  USB device code would need rework.
- **VBUS must be left unconnected in the jumper.** Otherwise `+5VOUT` reaches `+5VIN`, the
  CN809J switches off the battery, and the power would likely cycle.
- **It's awkward mechanically (Read from M5's model).** The port is on the Cardputer's end,
  about 15mm forward of the cap and just above the audio jack. The jumper needs a short flexible
  link with a right-angle plug, is easy to snag on a guitar, and makes the cap harder to remove.
  It doesn't look or feel like a cap.

**It's still useful as a bench test.** The `docs/hardware.md` adapter can test a USB MIDI device
on the Cardputer's own host hardware with no custom board, so it should be the first prototype
step (section 11).

### Recommendation

**Use the MAX3421E,** because it's the only option that meets the goals with one firmware image
and the USB-C port free. Being able to play a TriplePlay while connected to a computer and
charging is a real benefit, and one image means every fix goes through the normal update
path. For a small run, the chip's price doesn't matter. Its SD contention can be
designed around, because the firmware controls when SD is used.

**Move to the RP2040 if** prototype testing shows SD contention or CPU load can't be managed.

### The TriplePlay's unknown descriptors

| Possible TriplePlay behaviour | Effect on MAX3421E + TinyUSB | Response |
|---|---|---|
| Plain MIDI Streaming, or with Audio Control | Works | None |
| Composite, with a HID or vendor interface for the Fishman apps | Should work, others ignored | Check with a composite test device |
| Several virtual cables | Works, but the firmware must pick or merge them | Firmware merges them, and the monitor screen shows the cable number |
| More than one IN endpoint | **Fails to enumerate** | Dedicated host driver |
| Interrupt rather than bulk endpoint | Probably works, since `midi_host.c` doesn't check the type | Test, and note the driver ignores the polling interval |
| Needs a Fishman-specific message to start | Silent | Capture from a real unit, then add it |
| Reports high current in its descriptor | Host ignores it, and the switch limit applies | Show `bMaxPower` on the screen |

Reviews and forum posts describe TriplePlay models as class compliant, and Fishman says the
Express works with "any computer, tablet, or device that accepts USB MIDI". That's encouraging
but doesn't describe the descriptors. **Reading them from a real unit (section 11) replaces this
table with facts.** The firmware should still save a descriptor dump to microSD on connection, for
diagnosing other USB devices and firmware versions.

## 4. Block diagram

```
Cardputer-ADV EXT header
 │
 ├─ G40 G14 G39 (SPI2, shared with microSD) ─┐
 ├─ G5 CS, G4 INT, G3 RESET ─────────────────┤
 │                                           ▼
 │                                  ┌──────────────────┐
 │                         12MHz ───┤ U1 MAX3421E      ├── GPOUT1 ─► LED
 │                                  └──┬────┬───────┬──┘
 │                         GPOUT0 EN   │    │ GPIN0 │ D+ D-, 33Ω, ESD
 │                                     ▼    │ FAULT │
 ├─ +5VOUT ─┬─► 22µF ──► ┌──────────────┐   │       │
 │          │            │ U2 TPS2553-1 ├───┘       │
 │          │            │ 600mA limit  │           │
 │          │            └──────┬───────┘           │
 │          │                   │ VBUS, 120µF       │
 │          │                   ▼                   ▼
 │          │            ┌──────────────────────────────┐
 │          │            │ J2 USB-C (56k on CC1, CC2)   ├──► TriplePlay Express
 │          │            └──────────────────────────────┘
 │          │
 │          ├─► U3 LDO ──► 3V3 (U1, U4 logic, pull-ups)
 │          │
 │          └─► U5 buffer power, 5V
 │
 ├─ G13 ──► U5A ── 220Ω ── FB ── J3 tip  ┐
 ├─ G6  ──► U5B ── 220Ω ── FB ── J3 ring ├─ TRS MIDI OUT (sleeve to GND)
 │                                       ┘
 ├─ G15 ◄── U4 TLP2391 ◄── 220Ω ── FB ── J4 tip  ┐
 │                     ◄────────── FB ── J4 ring ├─ TRS MIDI IN (sleeve not to GND)
 │                                               ┘
 ├─ GND
 └─ 5VIN, G8, G9: not connected
```

## 5. Power budget

The Cardputer figure is M5's published "operating" number, 120.2mA at 4.2V, or about 0.5W. M5
doesn't say what it includes, so it needs measuring with this firmware running.

### Cap load at 5V

| Load | Expected | Worst case | Source |
|---|---|---|---|
| MAX3421E | About 20mA (Estimate) | 45mA + 10mA VL | Datasheet: 8.7mA idle typical, 15mA max, and 45mA when transmitting continuously. Real use is mostly idle |
| TLP2391 | 1mA | 1mA | Datasheet |
| TRS out, averaged | 3mA | 5.5mA while sending | Calc |
| LED, pull-ups, load switch, LDO | 4mA | 4mA | Estimate |
| Subtotal, cap logic and MIDI | **About 28mA** | **About 65mA** | The LDO passes current through, so these are also the currents at 5V |
| **TriplePlay Express** | **100mA guess** | **500mA** | **Unknown** |
| **Total** | **128mA** | **565mA** | |

**About the 100mA guess:** Fishman publishes no number. A retailer listing gives iOS
compatibility through Apple's Lightning to USB Camera Adapter, and as I recall that adapter
rejects devices asking for more than about 100mA. If both hold, the device is low current, but
that's a chain of inference, not a measurement.

### Runtime

Assumes 87% boost efficiency and 85% of the battery's energy being usable (both Estimates).
Battery voltage is taken as 3.7V, and the two capacities reflect M5's July 2026 change.

| Scenario | 5V load | Total power | Battery current at 3.7V | 1500mAh | 1750mAh |
|---|---|---|---|---|---|
| Cardputer alone, no cap | 0mA | 0.51W | 136mA | 9.3h | 10.9h |
| Sequencer, TRS only, VBUS off | 8mA | 0.55W | 150mA | 8.5h | 9.9h |
| Guitar, 50mA device | 78mA | 0.98W | 265mA | 4.8h | 5.6h |
| **Guitar, 100mA device (planning figure)** | **128mA** | **1.28W** | **347mA** | **3.7h** | **4.3h** |
| Guitar, 150mA device | 178mA | 1.59W | 429mA | 3.0h | 3.5h |
| Guitar, 250mA device | 278mA | 2.20W | 593mA | 2.1h | 2.5h |
| Worst case, 500mA device and 0.8W Cardputer (assumed) | 565mA | 4.24W | 1145mA | 1.1h, likely browns out first | 1.3h |

**Plugged in, the battery doesn't matter.** Power from the USB-C port goes through the 1A fuse to
`+5VIN`, and `+5VOUT` keeps running from it through the D1 diode and the boost converter. Charging
at about 300mA adds to that total, so about 1A is the budget for the whole system.

## 6. Battery comparison

The realistic ways to give the cap its own battery are:

- **A. Internal only.** Cap runs from `+5VOUT`.
- **B. Separate cap battery.** A LiPo, charger and boost converter power the cap's USB port and
  logic only. It charges from `+5VIN` through a diode and only when USB-C is connected, and it never
  connects to `+5VOUT`.
- **C. Cap battery feeding `+5VIN`.** **Rejected.** The CN809J disconnects the internal battery, and
  the TP4057 charges it from the cap's battery. All that energy goes through a boost and a linear
  charger, wasting a lot of it, and the Cardputer's battery is no longer in use. The cap's 5V would
  also show up on Grove when its switch is set to `+5VIN`.

| | A. Internal only | B. Cap battery that fits (200 to 350mAh) | B. Large cap battery (1000mAh) |
|---|---|---|---|
| **Runtime, 100mA device** (Calc) | 3.7h | **0.9 to 1.5h, then no guitar** | 4.3h |
| **Runtime, 250mA device** (Calc) | 2.1h | 0.4 to 0.7h | 2.0h |
| **Cardputer sag risk** | Present, needs testing | **None from the TriplePlay** | **None from the TriplePlay** |
| **Fits 1262 shape** | **Yes** | Barely, with little room left (Estimate) | **No, about 6mm or more extra thickness** |
| **Added weight** (Estimate) | 0g | 10g | 25g or more |
| **Added parts cost** (Estimate) | $0 | $10 to $15 | $15 to $20 |
| **Charging** | Same as today | Needs its own charger and a way to report state | Same |
| **Safety and shipping** | No added cell | LiPo pouch against connectors, and lithium shipping rules apply | Same |
| **On/off** | Follows Cardputer | Needs its own switching so it doesn't drain when the Cardputer's off | Same |

**Recommendation: internal battery only (A).** A cell that fits inside the 1262 shape can't match
the internal battery. A cap battery ends the session after about an hour, whereas the Cardputer's
battery runs about 3.7 hours with the same device. To do better, the cap's battery has to be about
1000mAh, which is two-thirds the size of the Cardputer's own and loses the 1262 shape.

**The one real benefit of B is removing the sag risk,** which only matters if the TriplePlay turns
out to draw much more than expected.

**For long sessions, use a power bank.** A small one in the Cardputer's USB-C port runs everything
and charges the internal battery, with no cap changes. A short right-angle cable and a strap-mounted
bank would suit guitar use.

**What would change this:** the TriplePlay drawing more than about 250mA, or the bench test in
section 11 showing resets at realistic loads. Then B is worth a revision, using a cell in a thicker
enclosure.

## 7. Schematic-level design

### Header connections

| Signal | Cap net | Direction | Notes |
|---|---|---|---|
| G40 | `SPI_SCK` | S3 to cap | Shared with microSD |
| G14 | `SPI_MOSI` | S3 to cap | Shared with microSD |
| G39 | `SPI_MISO` | Cap to S3 | Shared. High impedance when `SS` is high (Datasheet) |
| G5 | `USB_CS` | S3 to cap | 10k pull-up, so it's deselected during boot and SD setup |
| G4 | `USB_INT` | Cap to S3 | Push-pull in edge mode, as TinyUSB configures it (Datasheet) |
| G3 | `USB_RST` | S3 to cap | 10k pull-up. A comment in TinyUSB says the driver doesn't seem to work without it. G3 is an ESP32-S3 strapping pin for JTAG, normally ignored unless an eFuse is set (recalled) |
| G13 | `TRS_DRV_A` | S3 to cap | 10k pull-up. Drives tip |
| G6 | `TRS_DRV_B` | S3 to cap | 10k pull-up. Drives ring |
| G15 | `TRS_RX` | Cap to S3 | Push-pull from opto |
| 5VOUT | `+5VOUT` | Power in | The cap's only supply |
| GND | `GND` | | |
| 5VIN | Not connected | | **Must never connect to `+5VOUT`** |
| G8, G9 | Not connected | | Shared I2C with the codec, keyboard and IMU |

The cap uses no pins beyond those M5's own caps use. Unknown firmware leaves it inert: the VBUS
switch stays off and both MIDI drivers stay idle because of the pull-ups (Estimate, from the design).

### USB host

**U1, MAX3421EETJ+ (TQFN-32, 5 x 5mm).** Pin numbers are from the datasheet.

| Pin | Name | Connects to |
|---|---|---|
| 2 | VL | `3V3`, 100nF |
| 3, 19, EP | GND | `GND` |
| 4 | GPOUT0 | `VBUS_EN` |
| 5 | GPOUT1 | LED through 1k to `GND` |
| 12 | RES | `USB_RST` |
| 13 | SCLK | `SPI_SCK` |
| 14 | SS | `USB_CS` |
| 15 | MISO | `SPI_MISO` |
| 16 | MOSI | `SPI_MOSI` |
| 18 | INT | `USB_INT` |
| 20 | D- | 33Ω 1% to `USB_DM` |
| 21 | D+ | 33Ω 1% to `USB_DP` |
| 22 | VBCOMP | 1µF to `GND`, not otherwise connected (not needed for host mode) |
| 23 | VCC | `3V3`, 1µF as close as possible, as well as 2.2µF and 100nF like M5's module |
| 24, 25 | XI, XO | 12MHz ±0.25% crystal, with load caps chosen for the crystal (M5 uses 18pF) |
| 26 | GPIN0 | `VBUS_FAULT_N` (internal pull-up, Datasheet) |
| Others | GPIN, GPOUT, GPX | Not connected |

Using the MAX3421E's own GPIO for VBUS saves two ESP32 pins. At power-on its registers clear, and the
100k on EN holds VBUS off until firmware turns it on. A chip reset leaves GPOUT unchanged (Datasheet),
so firmware must set VBUS deliberately at startup rather than assume it's off after an ESP32 reset.

**U2, TPS2553DBVR-1 (SOT-23-6), VBUS switch.**

| Pin | Name | Connects to |
|---|---|---|
| 1 | IN | `+5VOUT`, 22µF and 100nF (same as the 1262's input) |
| 2 | GND | `GND` |
| 3 | EN | `VBUS_EN`, 100k to `GND` |
| 4 | FAULT | `VBUS_FAULT_N` |
| 5 | ILIM | 43.2k 1% to `GND` |
| 6 | OUT | `VBUS` |

- **Current limit:** 43.2k gives 550mA minimum, 605mA typical and 667mA maximum (Calc from the
  datasheet formulas, before resistor tolerance). The minimum clears a full USB 500mA.
- **Why `-1`:** it latches off on overload, whereas the standard version would sit at its current
  limit, pulling about 3.7W from the battery until firmware reacts.
- **Hot plug shouldn't false-trip (Calc):** charging 120µF to 5V at 550mA takes about 1.1ms, less than
  the fault deglitch time of 3ms minimum, 7.5ms typical. Toggling EN clears the latch (Datasheet).
- **Reverse protection:** if something pushes VBUS 135mV (typical) above its input, the switch turns
  off within about 5ms and flags a fault (Datasheet). That covers plugging in a computer through a
  USB-A to C cable.
- **Start-up dip:** `+5VOUT` has to charge 120µF when VBUS turns on, which could dip it. Try a lower
  limit or less capacitance if the bench test sees a reset.

**VBUS bulk:** 100µF polymer plus 22µF ceramic, about 120µF as TI's typical USB circuit shows. Fit
a removable 0Ω link or two-pin header in series, so a meter can read VBUS current on the prototype.

**J2, USB-C 16-pin socket (USB 2.0).**

| Net | Pins |
|---|---|
| `VBUS` | A4/B9, B4/A9 |
| `GND` | A1/B12, B1/A12, shell |
| `USB_DP` | A6, B6 |
| `USB_DM` | A7, B7 |
| CC1 and CC2 | A5 and B5, each 56k to `VBUS` |
| Not connected | SBU1, SBU2 |

- **56k to 5V advertises default USB current** (USB Type-C spec, recalled, so confirm it).
- **VBUS stays on rather than waiting for attach.** Strictly, a USB-C source should wait for the
  device's CC pull-down. This design keeps VBUS on, which is simpler, and in case the TriplePlay's
  CC wiring is unusual. The reverse protection above covers the main risk.
- **ESD: USBLC6-2SC6** near the connector. The chip's own D+ and D- protection is rated to ±15kV
  (Datasheet), and a connector that's plugged in on stage justifies extra protection.

**U3, AP2112K-3.3 (SOT-23-5), 3.3V LDO.** Input and EN on `+5VOUT`, 1µF on input and output. Its
specs are recalled, so check the datasheet. An LDO is simpler and quieter than the 1262's JW5712
buck, and costs only about 10mA extra at 5V (Estimate).

### TRS MIDI in

```
J4 tip ──── FB1 ──── 220Ω ──── U4 pin 1 ┐ TLP2391
J4 ring ─── FB2 ─────────────── U4 pin 3 ┘ (two LEDs, back to back)
J4 sleeve ── not connected, or 100nF to GND (spec option)

U4 VCC ── 3V3, 100nF to GND
U4 VO ─── TRS_RX (G15)
U4 GND ── GND
```

**Why TLP2391:** it runs from 2.7 to 5.5V, has a totem-pole output with no pull-up needed, and an
inverting output, so LED on reads as low, which is what a UART expects (Datasheet). **Its two reverse-parallel LEDs make MIDI IN work with either
TRS type,** and take the place of the spec's reverse-protection diode. Being back to back means
either polarity lights an LED.

**Loop current (Calc, with VF about 1.5V):**

| Sender | Loop resistance | Current | Threshold (2.3mA max at 3.3V) |
|---|---|---|---|
| 5V, 220Ω + 220Ω | 660Ω | 5.3mA | OK |
| 3.3V, 33Ω + 10Ω | 263Ω | 6.8mA | OK |
| 3.3V, 47Ω + 47Ω (a forum post says this is common) | 314Ω | 5.7mA | OK |

The datasheet's table lists IF as ±10mA, so all of these are within it. RB follows the 220Ω in the
spec's circuit.

**Other parts, if the TLP2391 is unavailable:**

| Part | Notes |
|---|---|
| TLP2361 + BAT54 Schottky bridge | Same family. About 4.4 to 5mA loop current. Costs more space |
| TLP2361 + 1N4148 bridge | **Don't use.** About 1.5mA from a 3.3V sender, below threshold |
| H11L1 | Long-established MIDI choice, works at 3.3V, but it's larger and has one LED, so needs a reverse diode and a switch or bridge for type handling |
| 6N138 | **Don't use.** Forum sources report that its datasheet doesn't allow 3.3V |

**Don't put ESD parts from MIDI IN to GND.** The spec says no MIDI IN pin connects directly to ground,
because that would defeat the isolation. If protection is wanted, use a bidirectional TVS between tip
and ring.

### TRS MIDI out

```
G13 (10k to 3V3) ─► U5A ─► 220Ω ── FB3 ── J3 tip
G6  (10k to 3V3) ─► U5B ─► 220Ω ── FB4 ── J3 ring
                                          J3 sleeve ── GND

U5 74AHCT2G125 (enables low), VCC on +5VOUT, 100nF
```

**Resistor values come from the spec.** CA-033 gives 220Ω + 220Ω at 5V, and 33Ω + 10Ω at 3.3V.
Ferrite beads are optional in the spec, and are 1kΩ at 100MHz (MMZ1608Y102BT or similar).

**Why 5V rather than 3.3V:**

| | 5V, 220Ω + 220Ω | 3.3V, 33Ω + 10Ω |
|---|---|---|
| Output short (Calc) | 23mA | **77mA,** well over what a GPIO should drive |
| Parts | Needs a level shifter | Could go straight from GPIO |

TRS plugs short their contacts while being plugged in, so shorts will really happen. 5V also runs
at the current older 5V gear was designed around.

The buffer runs from 5V but accepts 3.3V logic, with about a 2.0V input threshold (recalled, so check
it), so the S3 can drive it directly.

**Loop current into a standard receiver (Calc):** (4.8V - 1.2V) / 660Ω = 5.5mA.

### Type A and B handling

| Type | Tip | Ring | Brands (minimidi.world, secondary source) |
|---|---|---|---|
| A (MIDI standard) | Sink | Source | Korg, Make Noise, Akai, IK Multimedia |
| B | Source | Sink | Arturia, Novation, 1010music |

The sink carries the data, and the source stays high. Chase Bliss is reported in forum posts as "ring
active", which would be type B wiring, but **I found no official confirmation,** and the words used
for these types conflict between sources. This is why the choice shouldn't depend on any label.

**MIDI IN** handles both automatically through the TLP2391.

**MIDI OUT** is set in firmware, using the ESP32-S3's pin routing:

| Setting | G13 (tip) | G6 (ring) |
|---|---|---|
| Type A (default) | UART TX | Held high |
| Type B | Held high | UART TX |

Both pins high means no current flows, so a wrong setting just doesn't work, and nothing is damaged.
The setting goes in the menu, can be stored per synth profile, and can be flipped live if a device
isn't responding. This needs an extra GPIO and a dual buffer instead of a switch, but it means no
extra hole, nothing to knock on a guitar, and no need to reach behind the Cardputer. It also handles
TRS-to-TRS cables, where the idea of "type" depends on both ends.

## 8. Mechanical

**Follow the Cap LoRa-1262.** M5 publishes a drawing and an STL for it. The Cap LoRa868 has the same
outer size, so the difference between them doesn't matter for fit.

### Reference dimensions (Read, from M5's drawing and STL)

| Item | Value |
|---|---|
| Outer size | 84 x 24 x 15.3mm |
| Mounting | Two M2 x 4mm screws through tabs 56mm apart, 14mm from each end. M5 warns longer screws can damage the PCB inside |
| Header | 2 x 7, 2.54mm, centred on the 84mm length |
| 1262 weight | 22.1g without antenna |
| Cardputer | 84 x 54 x 19.6mm, 81g |

### How it sits on the Cardputer (Read from M5's models, assuming they share a coordinate frame)

- The header opening is in the top edge of the Cardputer's dark lower shell, with the cap's two
  tabs fitting into slots 56mm apart.
- The cap covers only the lower shell's top edge. **G0, power switch, microSD, reset and IR stay
  reachable,** since they're on the white upper shell.
- It rises about 9mm above the top edge and extends about 15mm behind the rear.
- On a table it acts as a foot, tilting the Cardputer about 15° (Calc).

### Space inside

- **PCB:** roughly 80 x 22mm (Estimate), parallel to the top face, with the header pins going through
  toward the Cardputer. Its exact position needs working out from the STL.
- **Above the PCB:** about 4 to 5mm (Estimate), for U1, passives and the LED.
- **Below the PCB, behind the Cardputer's rear:** about 8mm over an 84 x 15mm area (Estimate), so this
  is where the jacks and USB-C go.

### Connector placement

| Connector | Position | Why |
|---|---|---|
| **J2 USB-C** | Right end, same side as the Cardputer's USB-C and audio jack | Cable leaves sideways, with all the guitar's cables on one side |
| **J3 MIDI OUT, J4 MIDI IN** | Left end, side by side, about 10mm apart | Near the Grove port, grouping MIDI |

**Why the ends and not the other faces:**

- **Rear long edge:** there's plenty of room, but on a table the tilt points plugs into the surface.
- **Top face:** the best exit direction, but vertical jacks are too tall for the space above the PCB.
- **Ends:** plugs add about 35mm on each side (Estimate), but sit clear of the table and of the
  Cardputer's own ports.

**Clearances look workable (Calc from M5's model, confirm with a printed fit):** on the right end, the
Cardputer's audio plug is about 5mm from the cap's USB-C plug body. On the left, a Grove plug is about
6mm from the nearer TRS plug.

**Parts:** PJ-320-style side-entry TRS jacks, about 5mm tall and 12mm long (recalled, and LCSC variants
differ in pin count and footprint, so check the exact one). USB-C mid-mount socket, about 3.3mm tall
(recalled). Use a jack with a metal-reinforced shell or through-hole tabs if available, since
surface-mount jacks take all the force from a tugged cable through their solder joints.

**Don't copy the 1262's Grove port or antenna hole.** Grove on the cap has no use here, and the
Cardputer's own stays free for DIN MIDI.

### Mounting on a guitar

**It looks feasible.** The total weight is about 110g (Estimate: 81g for the Cardputer plus about
28g for the cap).

**Avoid permanent mounts unless Bay Mud wants one.** By this stage they can be asked, so settle the
mounting with them and try it on the actual Telecaster.

| Method | For | Against |
|---|---|---|
| **Printed clip on the strap (recommended)** | Nothing touches the guitar, easy to reach, cable tugs pull the strap and not the guitar | Moves slightly, cables run off the guitar and back |
| Bracket under the strap button | Solid, reuses an existing screw hole | Needs a design that fits. Levers on one screw |
| Hook-and-loop or Dual Lock on the pickguard or control plate | Simple | Adhesive may mark the finish, so check first |
| Rear magnets (M5's photo labels a magnet in the Cardputer) onto a steel plate | Quick to remove | Holding force is unknown, and magnets must stay away from pickups |

**Other guitar considerations:**

- **Cables:** a short right-angle USB-C cable to the controller, with a printed strain-relief saddle.
  The audio cable to the amp is the likely one to get pulled, and it goes into the Cardputer's jack,
  so tie it off first.
- **Pickup noise (Unknown):** the boost converter and display could couple noise into single coils if
  Bay Mud blends the guitar's own sound in. Test by moving the unit around a Tele while listening, and
  keep it well away from the pickups.
- **Keyboard:** mounted anywhere near the body, its keys are reachable but not visible while playing.
  The Fishman controller's own buttons may be more useful in performance.

## 9. Firmware changes

| File | Change |
|---|---|
| `platform/board.h` | Add the cap's pins |
| `platform/sd_card.cpp` | Split out SPI2 bus setup so SD and USB host share it. `sdMount()` currently also starts the bus, and tolerates a bus that's already running |
| New `platform/usb_host_midi.cpp` | MAX3421E callbacks and TinyUSB host, delivering events through the existing `MidiHandler` |
| `platform/din_midi.cpp` | Generalise so that Grove stays on UART1 and TRS uses UART2, with A/B pin routing |
| `firmware/CMakeLists.txt`, `platform/CMakeLists.txt` | Add TinyUSB's host sources and settings |
| `firmware/main/` | Add monitor screen, fault handling and menu settings |
| `seq` profiles | Add a TRS type field |

### TinyUSB integration (Read from the project's copy, not yet tried)

The `esp_tinyusb` component only compiles TinyUSB's device code, and its settings file has no host
options. `espressif__tinyusb` 0.21 does include `hcd_max3421.c`, `usbh.c` and `midi_host.c`. So the
platform component adds those sources and settings to the `tinyusb` library target from CMake, the
same way `esp_tinyusb` itself passes in `tusb_config.h`:

- Native USB stays device mode on port 0, and MAX3421E is host on port 1.
- Set `CFG_TUH_ENABLED`, `CFG_TUH_MAX3421`, `CFG_TUH_MIDI=1` and `CFG_TUSB_RHPORT1_MODE`.

**If this turns into a fight with `esp_tinyusb`, write the small dedicated driver instead.** It avoids
the integration entirely.

### Sharing the SPI bus

TinyUSB's ESP32 board file controls CS with a plain GPIO and calls `spi_device_transmit`, which isn't
safe with a second device on the bus: an SD transaction could run while the MAX3421E's CS is low.
The firmware's versions of these callbacks should do this instead:

```cpp
void tuh_max3421_spi_cs_api(uint8_t, bool active) {
  if (active) {
    spi_device_acquire_bus(gHandle, portMAX_DELAY);
    gpio_set_level(board::kUsbCs, 0);
  } else {
    gpio_set_level(board::kUsbCs, 1);
    spi_device_release_bus(gHandle);
  }
}
```

Use `spi_device_polling_transmit` while holding the bus, to reduce overhead.

### Other firmware work

- **Descriptor dump:** on connection, save the device and configuration descriptors, `bMaxPower` and
  the chip revision to microSD, and show them on the monitor screen. This helps with bring-up and with
  any other USB device someone plugs in.
- **MIDI handling:** merge virtual cables, show the cable number on the monitor, and ignore sysex for
  now, since `decodeUsbPacket` already skips it. Send all notes off if the device disconnects.
- **Power:**
  - Read the battery on G10 (Read: it's `VBAT_IN` through a 100k/100k divider).
  - Warn at low battery, and turn VBUS off below about 3.5V under load (Estimate, set from testing).
  - Check the brownout detector's setting in `sdkconfig`.
- **VBUS control:** turn it on after chip setup, read `VBUS_FAULT_N`, show a clear on-screen message
  on fault, and let the user retry with a key. Toggling EN clears the latch.
- **Sequencer mode:** keep VBUS off unless a USB device is wanted, to save power.
- **SD discipline:** don't write during playback. Make the SD load and save paths check for this.
- **Quick-start guide:** cover setting TriplePlay Multi-Channel Mode in Fishman's Utility, and matching
  the pitch bend range. Fishman calls ±2 and ±12 the most common values.

The latency target stays under 10ms from USB to audio. Polling adds up to about 1.5ms (Estimate) to
the 6ms of audio buffering already in `docs/bringup.md`.

## 10. Rough BOM

For one unit, from indicative listings and estimates, not quotes. Check live stock before ordering.

| Ref | Part | Qty | Each (USD) | Source |
|---|---|---|---|---|
| U1 | MAX3421EETJ+ | 1 | $9 to $19 | Distributor listings, wide range |
| U2 | TPS2553DBVR-1 | 1 | $1.50 | Estimate |
| U3 | AP2112K-3.3TRG1 | 1 | $0.30 | Estimate |
| U4 | TLP2391(TPL,E | 1 | $1.25 | LCSC listing, showed zero stock in a snapshot, DigiKey listed stock |
| U5 | 74AHCT2G125 | 1 | $0.30 | Estimate |
| | USBLC6-2SC6 | 1 | $0.30 | Estimate |
| Y1 | 12MHz crystal, 3225 | 1 | $0.30 | Estimate |
| J2 | USB-C 16-pin socket | 1 | $0.30 | Estimate |
| J3, J4 | 3.5mm TRS side-entry | 2 | $0.25 | Estimate |
| P1 | 2 x 7 pin header, 2.54mm | 1 | $0.30 | Estimate, length to be confirmed |
| | 100µF polymer capacitor | 1 | $0.80 | Estimate |
| FB1 to FB4 | Ferrite bead, 1kΩ at 100MHz | 4 | $0.05 | Estimate |
| | Resistors, ceramics, LED | About 25 | $0.02 | Estimate |
| | **Parts subtotal** | | **About $16 to $26** | |
| | PCB, 5 pieces, 2-layer | 1 lot | $5 to $15 | Estimate. 4-layer would help USB and ground, for about $10 to $20 more |
| | PCB assembly, or hand-solder | 1 lot | $0 to $30 | Estimate. QFN by hand needs hot air |
| | Printed enclosure | 1 | $5 to $20 | Estimate |
| | M2 x 4mm screws | 2 | Minimal | |
| | **One unit, all in** | | **About $30 to $90** | Depends mostly on assembly |

An own-battery version would add about $10 to $20 for the cell, charger, boost and switching.

## 11. Before ordering boards

In order, cheapest and most decisive first.

**A real TriplePlay Express, needing only a Mac or Pi and a USB meter:**

- [ ] Current with a USB meter: idle, playing hard, and at plug-in.
- [ ] `lsusb -v` on a Mac or Pi: endpoints, interfaces, cables, `bMaxPower`, packet size.
- [ ] Whether it powers up and enumerates with VBUS always on and 56k on CC1 and CC2. A USB-C
      breakout and a bench supply can test this.
- [ ] Which channel carries which string, and the bend range in each mode.
- [ ] MIDI capture of real playing, including how quickly it sends after a note.

**What these results decide:**

| Result | Effect on the design |
|---|---|
| Draws more than about 250mA | Revisit the own-battery option in section 6 |
| More than one IN or OUT endpoint | Write the dedicated host driver instead of using `midi_host.c` |
| Won't power up with that USB-C wiring | Fix the CC or VBUS design before layout |

**Measure on the Cardputer, needing only load resistors:**

- [ ] Running current with this firmware at 3.7V and 4.2V, in both modes.
- [ ] `+5VOUT` voltage and ripple at 0, 100, 200, 300 and 500mA, using power resistors on the
      Grove port with its switch on `+5VOUT`, which is the same rail as the EXT pin.
- [ ] Lowest cell voltage at which the Cardputer stays up at each load, with audio playing and the
      display on, down through a full discharge.
- [ ] Reset test: step the load on and off with 120µF on the load.
- [ ] Battery capacity on your unit, since sources disagree.
- [ ] 3.3V and audio noise at each load. Watch for whine on the jack, since it's the product.

**Prove the USB host choice without a custom board:**

- [ ] Run a MAX3421E board on the Cardputer, either Adafruit's FeatherWing (5858, listed at $14.95)
      or M5's Module USB, wired to the EXT header. It needs its own 3.3V regulator, since the header
      has none.
- [ ] Get TinyUSB host alongside the existing USB device, with `midi_host.c`.
- [ ] Try at least three class-compliant controllers, a composite one, and a hub.
- [ ] Measure latency from pad hit to audio out, with and without host polling.
- [ ] Measure core 0 load with polling at 20MHz, and audio underruns.
- [ ] Measure the stall when SD writes happen during play, with a typical card and a cheap one.
- [ ] Confirm SD and the display still work with the MAX3421E on the bus, at the chosen SPI speed,
      and that the Launcher and M5's stock firmware still boot with the cap attached.
- [ ] As a comparison, try `docs/hardware.md`'s adapter with ESP-IDF's native host, to tell driver
      problems apart from device problems.

**Check TRS on a breadboard:**

- [ ] TLP2391 with a 3.3V sender, a 5V sender and your H4MIDI, in both polarities, checking edges on
      a scope. Confirm its footprint and input pinout.
- [ ] Output into a type A and a type B device, ideally a Chase Bliss pedal. Confirm a short between
      tip, ring and sleeve is harmless.

**Check the fit:**

- [ ] Header pin length and the depth of the Cardputer's header opening. The STL doesn't show the
      header itself, and a real 1262 cap would settle it.
- [ ] Print the enclosure and test it on the Cardputer with real plugs, including the fattest MIDI
      cable you expect. Confirm M2 x 4mm screws reach.
- [ ] Confirm the board revision hasn't changed these schematics. M5's July 2026 battery change means
      newer units might differ.

**Check parts:**

- [ ] Live stock for the MAX3421E and TLP2391.
- [ ] Datasheets for the parts marked as recalled: AP2112K, 74AHCT2G125, USB-C footprint, jacks, and
      the 56k Rp value from the USB Type-C spec.

## 12. Decisions for you

The design goes ahead on the recommended defaults unless you say otherwise.

| Decision | Default | Why it's your call |
|---|---|---|
| Assembly | PCB assembly house | Cost versus doing a QFN by hand |
| USB MIDI out to USB synths | Not a first-version goal | The hardware allows it, but it needs driver and revision testing |
| Mounting and connector sides | Strap clip, USB-C right, TRS left | Bay Mud can be asked by this stage, and their answer may change them |

## Sources

- [Cardputer-ADV docs](https://docs.m5stack.com/en/core/Cardputer-Adv) and
  [schematic](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1178/Sch_M5CardputerAdv_v1.0_2025_06_20_17_19_58.pdf)
- [Cap LoRa-1262 docs](https://docs.m5stack.com/en/cap/Cap_LoRa-1262),
  [schematic](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1208/U214-sche-Cap-LoRa1262_SCH_V1.1_20251029_2025_11_07_22_53_19.pdf),
  [drawing](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1208/U214-00-cap1262-model-size.pdf) and
  [STL](https://github.com/m5stack/M5_Hardware/tree/master/Products/U214_Cap_LoRa-1262/Structures)
- [Module USB v1.2 schematic](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/544/SCH_USBHost_V1.2.pdf)
- [MAX3421E datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX3421E.pdf)
- [TPS2553 datasheet](https://www.ti.com/lit/ds/symlink/tps2553.pdf)
- [TLP2391 datasheet](https://www.farnell.com/datasheets/2017813.pdf)
- [SY7088 preliminary note](https://datasheet.lcsc.com/lcsc/2108131730_Silergy-Corp-SY7088DGC_C178240.pdf)
- [MIDI CA-033](https://midi.org/wp-content/uploads/wpforo/default_attachments/1709416667-ca33-MIDI-10-Electrical-Specification-Update.pdf)
- [TriplePlay Utility manual](https://fishman.com/wp-content/uploads/2025/01/TriplePlayUtility-UserGuide.pdf) and
  [TriplePlay Express page](https://fishman.com/dp/tripleplay-express-midi-guitar-controller/)
- [usb_midi_host README](https://github.com/rppicomidi/usb_midi_host)
- TinyUSB 0.21 and ESP-IDF 5.4 source, as used by this project's build
- [minimidi.world](https://minimidi.world/) for TRS types
