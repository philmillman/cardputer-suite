# Workshop Cardputer

A second firmware for the Cardputer, in the same repo as the Bay Mud app. It writes
firmware to the program card in a Music Thing Modular
[Workshop Computer](https://github.com/TomWhitwell/Workshop_Computer), over USB, with no
laptop.

**Status:** being built, a phase at a time. Nothing here has been run against a real
Computer yet; the first board checks are at the end of this page.

| Phase | What it adds | State |
|---|---|---|
| 1 | The card writer: UF2 check, the Computer's boot protocol, write and read back | Done, desktop tests only |
| 2 | USB link to the Computer, the firmware itself, writing your own files from the SD card | Built, not yet on a board |
| 3 | The official catalogue of cards, and a script that fills the SD card from it | |
| 4 | Browsing the catalogue on the Cardputer | |
| 5 | WiFi: refresh the catalogue and fetch a card's firmware when it's wanted | |
| 6 | Naming the card that's in the slot | |

## How writing a card works

A program card is the Computer's own flash memory. With no card in the slot, a Computer
that's reset has nothing to run, so it waits on USB for a new firmware instead. That
waiting state is the way in, and the card goes into the slot once the Computer is in it.

1. Take the card out of the Computer.
2. Tap the Computer's reset button.
3. Plug the Computer into the Cardputer's USB-C port.
4. When the Cardputer says it has found the Computer, put the card in. Don't press reset.
5. Press Enter, and confirm.

The Cardputer checks the file, erases and writes the card, reads everything it wrote back
to compare, and restarts the Computer into the new firmware. A small firmware takes a few
seconds; a 16MB one takes minutes.

With the card already in, holding the boot button behind the top knob and tapping reset
gets to the same waiting state.

The Workshop System has to be switched on: it powers the Computer. The Cardputer doesn't
put power on its USB port.

## What it checks

- **The file**, before anything is sent: every block is for the RP2040, sits inside the
  card, and is in order. A file that fails isn't written at all. A file that also carries
  a build for another chip is fine; that part is skipped.
- **That a card is there.** The Computer can't tell whether a card took a write. With
  nothing in the slot its first erase may never finish, so that erase is one small one
  with a short wait. Then the first 4KB that isn't blank is read back straight away.
- **That the card is big enough.** Cards are 2MB or 16MB, and the Computer can't say
  which is in the slot. A small card repeats itself, so if writing the first 4KB makes it
  show up 2MB along as well, the card is 2MB, and a bigger firmware is stopped there.
- **Everything, at the end.** Every part of the card that was written is read back and
  compared before the Computer is restarted.

The card is erased from the firmware's first byte to its last, including any stretch the
firmware leaves empty, which is what the Workshop Computer site's flasher does. Nothing
past the firmware's end is touched.

If a write fails partway, the card is left half written and won't run until a write
succeeds. Start again from the empty slot. A failed write also ends the conversation with
the Computer, so it has to be reset before the next try, which the empty-slot steps do.

## Your own files

Put `.uf2` files in `wscards/local` on the SD card. They show on the Files page; Enter
on one starts the steps above. `R` looks at the folder again.

## Pages

| Page | What's on it |
|---|---|
| Files | Your own `.uf2` files |
| Computer | Whether a Computer is connected and ready, how to connect one, and a way to restart it |
| System | Brightness, SD card test, battery, free memory, and Flash mode |

The header shows **HOST** in green when a Computer is ready to be written, and amber when
something else is plugged in.

Keys are the Bay Mud app's: `;` and `.` move up and down, Enter opens, `` ` `` or Del goes
back, Tab changes page. Fn+b, or Flash mode on the System page, restarts the Cardputer
into its own flasher, which is how to put the Bay Mud app back.

## Building

From `firmware/`:

```bash
pio run -e cards -t upload
```

| Build | What it is |
|---|---|
| `cards` | Workshop Cardputer. The USB port is a host, so there are no logs |
| `cards-diag` | The same with the USB host left out, so the chip's serial port stays up for logs. It can't write a card |

It keeps its settings apart from the Bay Mud app's, so flashing one over the other loses
neither's.

## How it's built

| Part | Where | What it does |
|---|---|---|
| `cards` component | `firmware/components/cards` | The UF2 check, the boot protocol, the writer and the screens. No hardware, so the desktop tests run all of it |
| USB link | `firmware/components/platform/src/usb_picoboot.cpp` | Finds a Computer in its boot ROM and carries the writer's transfers |
| The firmware | `firmware/main/cards` | Start-up, settings, and the task that runs a write while the screen keeps drawing |

The Computer's boot ROM speaks PICOBOOT, the same protocol the Workshop Computer site's
flasher and `picotool` use. The command layouts follow that flasher's `picoboot.js` (MIT,
Piers Finlayson).

The desktop tests run the writer against a pretend boot ROM (`host/tests/fake_picoboot.h`)
that refuses anything out of order. The pretend ROM follows the real one's source
(`pico-bootrom-rp2040`) where that was read: the command layouts, the one-byte answer
after a read, and an erase that never finishes when the slot is empty. What a real empty
slot reads as, and whether a 2MB card really repeats itself past 2MB, are still to be
seen on the board.

## Phase 2 checks on the board

These decide whether the approach works at all, so they come before the catalogue and
WiFi are built on it. Flash `cards`, with a small `.uf2` in `wscards/local` on the SD
card. Simple MIDI from the Workshop Computer repo is a good one.

Cable first: measure before trusting it.

- [ ] With the OTG adapter and A-to-C cable that worked for the H4MIDI: no voltage on the
      Cardputer's side of VBUS that shouldn't be there, and nothing gets warm.
- [ ] Only then a plain C-to-C cable. A Rev 1.1 Computer senses which end is the host and
      may put 5V on the cable. Note what VBUS reads and whether the Cardputer's battery
      icon changes.

Then the link:

- [ ] Empty slot, tap reset, plug in: the header's HOST goes green and the Computer page
      says it's ready.
- [ ] A Computer running a card, plugged in: HOST is amber or grey, never green.

Then a write:

- [ ] Files, Enter on the file: the steps show, then "Computer found".
- [ ] Card in, Enter, Yes: it writes, checks the card, and the Computer starts the new
      firmware.
- [ ] The same with the slot left empty: it should say there's no card within about three
      seconds. Note what it says and how long it took.
- [ ] A firmware bigger than 2MB on a 2MB card: it should stop at once saying the card is
      too small.
- [ ] Pull the cable during a write: it fails cleanly. Start again from the empty slot and
      the second write succeeds.
- [ ] Tab during a write does nothing.
- [ ] System page: note free memory, the lowest it has been, and the biggest block.
- [ ] Fn+b restarts into the flasher, and the Bay Mud app flashes and runs with its
      settings intact.
