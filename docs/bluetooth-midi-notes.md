# Bluetooth MIDI: what we tried

Bluetooth LE MIDI was built and tried on the board in November 2026, then taken out to
keep RAM free for audio and MIDI. These notes are for picking it up again.

## Summary

- It worked: a Mac connected and subscribed, and MIDI went both ways.
- It doesn't fit next to audio. Bluetooth takes about **47K of heap**. Sequencer and
  Guitar Synth have only **41K and 45K free** while running, with Bluetooth off.
- Only LFO mode, which has no audio, had room once the synth's effects buffers were
  moved out of its way.

## Where the code is

The work is in this branch's history, reverted by the commit that added these notes:

| Commit | What |
|---|---|
| `568b3c6` | BLE MIDI packet encoder and decoder, `midi/ble_packet`, with host tests. No hardware or RAM cost; reusable as is |
| `dd7c752` | NimBLE peripheral (`platform/ble_midi`), engine routing, System row, `BT` in the header, sdkconfig, 16-bit delay line |
| `0d06408` | "linked" state, a Bluetooth line in Diagnostics, connection logging |

Some later work was never committed. It's described under [Memory](#memory) below:
- the crash guard and RAM check;
- trimmed NimBLE pools;
- effects buffers on the heap;
- starting Bluetooth last.

## How it was built

- **Role:** peripheral only, so a Mac, iPad or phone connects to the Cardputer. Central,
  to connect out to gear like the H4MIDI WC, would need scanning, a device picker and more
  RAM.
- **Stack:** NimBLE from ESP-IDF 5.4.1, with the host and controller on core 0, away from
  the audio task on core 1. Bluedroid would be bigger.
- **GATT:** the standard MIDI service `03B80E5A-EDE8-4B33-A751-6CE34EC4C700` and
  characteristic `7772E5DB-3868-4112-A1A9-F2669D106BF3`, with read, write without response
  and notify. The service UUID goes in the advertisement and the name in the scan
  response.
- **Pairing:** Just Works with bonding, though macOS never asked to encrypt.
- **Sending:** never blocks. Events go into a spinlock-guarded ring from any task, and a
  small task packs them into notifications every 3ms. Each queue in the engine still has
  one writer: Bluetooth input had its own audio, sequencer and UI queues.
- **Setting:** off by default, and changing it restarted the board. It was saved as byte 9
  of the settings blob, so the blob grew to 10 bytes.

## What the board showed

- **macOS:** Audio MIDI Setup → MIDI Studio → Bluetooth → Connect. The log showed a
  connect, an MTU of 131 (as asked for), a connection update, then the subscribe on the MIDI
  characteristic. The Mac also subscribed to the Service Changed characteristic (handle 8),
  which the code has to ignore.
- **Reconnecting:** macOS doesn't reconnect by itself. Every board restart, including a
  mode switch, needs Connect clicked again. Without a clean `ble_gap_terminate` before
  restarting, the Mac also holds a dead link until its supervision timeout.
- **"waiting" on the board while the Mac looks connected** means linked but not subscribed,
  or a stale link. The UI needs a separate "linked" state to tell these apart.

## Memory

The ESP32-S3FN8 has no PSRAM. Everything below is internal RAM.

**Static RAM.** Turning on `CONFIG_BT_ENABLED` made the first build fail to link:
`dram0_0_seg` overflowed by 15.8KB. NimBLE itself adds only about 9KB of static data. The
rest of the overflow came from the S3's BLE controller, which shrinks the space left for
static data. Storing the delay line as 16-bit instead of float fixed the overflow by
saving 48KB, at a step 78dB below full scale. The delay keeps its full 0.75s.

**Heap.** Each boot stage logged its free heap. Measured in LFO mode, with 17 device
charts loaded:

| Point | Free | Largest block |
|---|---|---|
| Bluetooth started after DIN, before SD (first try) | not logged | SD then failed to mount |
| Before Bluetooth, effects static (second try) | 38K | 11K: **crash loop** |
| Before Bluetooth, effects on the heap | 117K | 52K |
| Running, Bluetooth on | 70K | 31K |

So Bluetooth costs about 47K with these pool sizes:

| Setting | Value |
|---|---|
| `MSYS_1_BLOCK_COUNT` | 8 |
| `MSYS_2_BLOCK_COUNT` | 8 |
| `TRANSPORT_ACL_FROM_LL_COUNT` | 8 |
| `TRANSPORT_EVT_COUNT` | 16 |
| `BT_CTRL_BLE_MAX_ACT` | 2 |
| `ATT_PREFERRED_MTU` | 131 |

With Bluetooth off, the free heap while running was 41K in Sequencer and 45K in Guitar
Synth.

**The crash loop.** Bluetooth starting short of heap crashed in controller set-up, and
since the setting stayed on, every start crashed the same way. It took the GO button to
get back into the flasher. Any return of Bluetooth needs both of these:
- a heap check before starting it: at least 64K free and a 24K block, from the numbers
  above;
- a guard that turns the setting off when the last boot crashed in the Bluetooth stage.
  `app_main` already keeps the stage in RTC memory across resets.

**Order matters.** Starting Bluetooth before the SD card left too little for the SD
mount, and the card stopped reading. Bluetooth has to start last, after the SD card,
device charts and engines.

## If we revisit it

To fit Bluetooth beside audio, roughly 25K more is needed in Sequencer mode and 20K in
Guitar Synth, plus room to keep running. Saving a big project encodes it into a heap
buffer of up to about 20K. Candidates:

| Saving | About | Cost |
|---|---|---|
| Effects buffers from the heap, allocated only in audio modes | 81K in LFO only | None for audio modes; allocate first, while the heap is whole |
| 16-bit delay line | 48K | Passed the delay tests; not yet checked by ear |
| 16-bit reverb and ensemble buffers | 16K | A quieter noise floor to check by ear |
| Hand `gProject` and `gSequencer` to the heap in Guitar Synth (`heap_caps_add_region`) | 34K in Guitar only | Nothing uses them in that mode |
| Audio task stack 6K → 4.5K, sequencer 4K → 3K | 3K | Measured use is about 1.2K and 0.6K |
| Delay line 0.75s → 0.5s | 16K | Changes the "tape" preset (0.62s) and the Delay time macro's range |
| Stream project saves instead of encoding to one buffer | Avoids a ~20K peak | Needs a streaming writer in `project_io` |

Clock over Bluetooth was never measured. BLE connection intervals are 7.5–15ms, so expect
it to be looser than USB.
