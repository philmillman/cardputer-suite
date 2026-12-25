# Workshop Cardputer

One of the four firmwares in Cardputer Suite, with Bay Mud, Sistra Cardputer and Clackputer. It
writes firmware to the program card in a Music Thing Modular
[Workshop Computer](https://github.com/TomWhitwell/Workshop_Computer), over USB, with no
laptop. Its user manual is [workshop-manual.pdf](workshop-manual.pdf), made by
`host/tools/make_manual.py` from `host/tools/manual_content.py`.

**Status:** all six phases are built and work on a board. On 13 November 2026 it joined
WiFi, fetched the catalogue and firmwares, wrote two cards that run, named the card in
the slot, said so when the slot was empty, and recovered from a pulled cable.
[The first board run](#first-board-run-13-november-2026) has the details, and the
checklists after it show what's left: mostly a card too small for its firmware, your own
files, and the voltage on the cable.

| Phase | What it adds | State |
|---|---|---|
| 1 | The card writer: UF2 check, the Computer's boot protocol, write and read back | Two cards written on a board; an empty slot and a pulled cable handled. A card too small: desktop tests only |
| 2 | USB link to the Computer, the firmware itself, writing your own files from the SD card | The link and a write work on a board. Your own files not tried |
| 3 | The official catalogue of cards, and a script that fills the SD card from it | The index is built on a board. The fetch script: desktop only |
| 4 | Browsing the catalogue on the Cardputer | Used on a board to pick and write two cards |
| 5 | WiFi: refresh the catalogue and fetch a card's firmware when it's wanted | Works on a board |
| 6 | Naming the card that's in the slot | Named one card on a board |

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
put power on its USB port. With an OTG adapter at the Computer's end it goes the other
way: the Computer powers the Cardputer, enough to run it with its battery switched off.
[The first board run](#first-board-run-13-november-2026) has what's known about that, and
what isn't.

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
succeeds. A failed write also ends the conversation with the Computer. After a pulled
cable, plugging it back in is enough: the Computer is still waiting, and Enter on the
Cardputer starts the write again. If the Computer itself stopped answering, start again
from the empty slot.

## Your own files

Put `.uf2` files in `wscards/local` on the SD card. They show on the Files page; Enter
on one starts the steps above. `R` looks at the folder again.

## The catalogue

The Workshop Computer site publishes every program card in one file,
[cards.json](https://computer.musicthing.co.uk/cards.json), with each firmware's download
address and SHA-256. Nothing from it is kept in this repo: the firmwares belong to their
authors, under the licences the catalogue lists.

The SD card page at [cardputer.philmill.dev/sd](https://cardputer.philmill.dev/sd/)
(`web/src/sd/`) fills the card from a card reader, in Chrome or Edge: it copies the
catalogue, then the firmware of the cards ticked, each checked against its hash before
it's kept, with the same host rules as the script. It also removes a card's firmware, and
the files the catalogue no longer lists.

A script does the same from the command line. From `host/`:

```bash
python3 tools/fetch_cards.py /Volumes/SDCARD
```

It takes the catalogue and every firmware, about 130MB, checking each file against its
hash and skipping ones already there. `--no-firmware` takes the catalogue alone,
`--only "simple midi"` takes matching cards, and `--dry-run` shows what it would do.

| On the SD card | What it is |
|---|---|
| `wscards/cards.json` | The catalogue, as downloaded |
| `wscards/fingerprints.json` | For naming the card in the slot, later |
| `wscards/index.txt` | Made by the Cardputer from `cards.json`: one short record a card |
| `wscards/panels.txt` | Made with the index: each card's panel controls |
| `wscards/readme/<id>.md` | The README of a card whose catalogue entry doesn't describe its panel |
| `wscards/uf2/<sha256>.uf2` | Each firmware, named by its hash |
| `wscards/local/` | Your own files |
| `wscards/notes/<id>.txt` | Your note on a card, plain text |
| `wscards/scores.txt` | The stars you've given cards: one `<id><tab><stars>` line a card |

`cards.json` is 3MB, most of it panel drawings, which is more than the Cardputer can
hold. It reads the file through once in small pieces and writes `index.txt`, about 140KB
of plain text, then keeps only each card's title, date and place in memory. The format is at
the top of `firmware/components/cards/include/cards/catalog.h`. The screen's font is
plain ASCII, so accents and curly quotes are folded to their nearest plain character.

In the same pass it writes `panels.txt`, about 380KB: what each card's `info.yaml` says
about the panel (each knob, jack and LED's label and description, the switch positions,
and the views per switch position), which `cards.json` carries as `panel`, `switch_modes`,
`leds` and `panel_views`. A view's entries are only the ones that differ from the panel
as it always is. The index points at each card's block. On 30 November 2026, 142 of the
152 cards describe their panel, and the biggest block is 9KB.

The other 10 describe nothing, so the index has their README's address instead, turned
from the github.com page the catalogue gives into raw.githubusercontent.com. Both the
script and the SD card page copy those READMEs to `wscards/readme/`, by the same rules as
the firmware, and the Cardputer can fetch one over WiFi. Index version 2 brought all
this; a board with a version 1 index makes a new one from the `cards.json` it has.

The firmware's own file check can be run over a folder of real firmwares, to find any it
would refuse before a card does:

```bash
make cards-check DIR=/Volumes/SDCARD/wscards/uf2
```

All 157 firmwares in the catalogue of 13 November 2026 pass. Two of them, Duo MIDI and
Krell, put a settings page at the top of the card first in the file and the program
after it, which is why the check takes a file in several rising runs.

## Pages

| Page | What's on it |
|---|---|
| Cards | The catalogue. A green square marks a card whose firmware is on the SD card, a hollow one a card with only some of it, and a card you've given stars shows how many. Enter opens a card, which has its firmwares, your Score and Notes, Panel controls (or README) and About this card |
| Files | Your own `.uf2` files |
| Computer | Whether a Computer is connected and ready, how to connect one, what's on the card in its slot, and a way to restart it |
| Network | WiFi: joining a network, updating the catalogue, turning it off |
| System | Brightness, Press any key, SD card test, battery, free memory, Back to Bay Mud, and Flash mode; an 8mu row appears while one is connected |
| 8mu | Editing a Music Thing Modular 8mu's current bank and device options |

On the Cards page, `,` and `/` move a screenful, and a letter or digit jumps to the next
card starting with it. Space changes which cards show: all of them, the ones with firmware
on the SD card, the ones not on it yet, or the ones you've given stars. The page's title
says which, and how many: "All cards 148", "On SD card 3", "Not on SD 137", "Rated 12".
Cards are listed A to Z by title; `=` steps on to the most recently updated first, by the
date the catalogue gives, then to the most stars first, and back to A to Z; `-` steps the
other way. A card's page shows who made it, its version and what it does, then
its firmwares with their sizes; Enter on one starts the steps for writing it, and "About
this card" opens its longer description.

Under the firmwares, Score shows the stars you've given the card, for keeping track of
what you've tried and what you thought of it. On the card's page, 1 to 5 give it that many
and 0 takes them away; on the Score row, `=` and `-` (or Enter) step them. They're kept in
`wscards/scores.txt`, one line a card: its id from the catalogue, a tab, and the stars.
The file can be read and changed on a computer: a space works in place of the tab, a line
starting with `#` is a comment, and lines the Cardputer can't read, or for cards the
catalogue no longer lists, are kept as they are.

Notes opens your note on the card, plain text kept in `wscards/notes/<id>.txt`, so it can
be written or read on a computer as well. A note with nothing in it opens ready to type.
Otherwise Enter starts editing it: every plain key types, Shift gives capitals and the
symbols on the keycaps, Fn with `;` `.` `,` `/` moves the cursor, Enter breaks the line,
and Del rubs out. `` ` `` finishes, asking whether to save a change; No throws it away, and
`` ` `` again goes back to editing. Tab and the Fn shortcuts wait until it's finished.
Saving a note with nothing in it deletes the file. The board's font is plain ASCII, so a
note written on a computer shows its accented letters and curly quotes as their nearest
plain ones, and saving it on the board keeps them that way. Up to 4096 characters are shown
and edited; a longer note shows its start and can't be edited on the board.

"Panel controls" shows what the card does with the Computer's panel, from its
`info.yaml`: the knobs, the switch, the jacks in and out and the LEDs, with each one's
name on the panel (Main, Knob X, Audio In 1, CV Out 2, LED 0), its label and its
description, in the order they are on the panel. A jack whose type isn't the one its name
says, like an audio input taking CV, says "(as CV)". Where the switch changes things,
Space steps between a view for each position (or a card's own layouts, like MLRws's Grid
and Gridless), starting on the one the site shows first. A card that doesn't describe
its panel has "README" there instead: the card's README as plain text, without its
pictures, videos or HTML. Enter fetches it over WiFi when it isn't on the SD card, and r
fetches it again. The page reads what it shows from the SD card when it opens, and lets
it go when it closes. A firmware that needs a 16MB card says so, here
and again before it's written. Enter on one that isn't on the SD card offers to fetch it
over WiFi.

The first start after the SD card is filled spends a few seconds reading the catalogue,
with a bar on the Cards page. After that it opens straight away.

## The 8mu

The same USB host also watches for a Music Thing Modular 8mu, and the 8mu page edits it
from the Cardputer.

The main page has:

- **Bank:** left and right, or Enter for the next bank, send a Program Change to the 8mu.
  Changing bank with unsaved edits asks first.
- **Status:** the version and whether the page has unsaved changes. It also says when the
  8mu has changed bank on its own.
- **Faders & motion:** the 16 analogue controls. Each has a USB and a TRS channel and CC;
  channel 0 turns it off. Enter opens a field for typing, and the arrows step it.
- **Buttons:** the four buttons. Each has USB and TRS channel, mode (note or CC), note or
  CC number, and velocity or on value.
- **Options:** LED flash, rotate 180°, MIDI thru, and TRS type A or B.
- **Write to 8mu:** asks first, sends the current bank and the device options, then reads
  them back to check.
- **Monitor:** the last USB CC or note seen from each control and button.
- **Save all banks:** steps through all eight banks, reads each, and keeps them in
  `8mu/backup.8mu` on the SD card, then restores the bank the 8mu was on.
- **Load all banks:** writes each bank from that file back to the 8mu, checking it after
  each one, then restores the bank it started on.
- **Reload from 8mu:** throws away edits and reads the current bank again.

An 8mu v1 needs firmware 1.5.0 or newer; the page says so when it's too old. The 8mu
reports and accepts one bank at a time, so direct editing applies to the bank it is on;
the backup rows are what cover all eight. The protocol and its tests are in
`firmware/components/cards/src/eightmu.cpp`.

**First board run, 16 December 2026:** a v2 8mu on firmware 1.0.0 showed `v2 1.0.0  bank 8`.
Switching banks on the 8mu changed the row, unplugging removed it and plugging it back
restored it, and the Workshop Computer's card writer still worked with the shared host.

### 8mu editor checks on the board

The first full run was on 17 December 2026. Writing needed one host fix: the Cardputer
now queues the whole SysEx before starting the USB transfer, so the 8mu sees more than
the first three bytes at once. After that, a value written on the Cardputer appeared in
the web editor, and a value written in the web editor appeared in the Cardputer.

- [x] The `8mu` page opens, shows the version and bank, and lists Faders & motion,
      Buttons and Options.
- [x] Edit a fader's USB CC, write it, and see `Saved`; the 8mu sends that CC from the new
      number.
- [x] Edit its TRS channel and CC too, with a TRS synth listening.
- [x] Change a button's mode and values, write, and check the button on the 8mu.
- [x] Change an option, write, and check it on the 8mu.
- [x] Change bank from the page, with and without unsaved changes. No asks before
      discarding, and Yes switches.
- [x] Change bank on the 8mu itself while the page is clean, then while it has unsaved
      changes: the page follows in the first case and warns in the second.
- [x] Unplug the 8mu while the page is open and plug it back in; the page recovers.
- [ ] Save all banks, change a value in one, load the backup, and check that every bank
      came back.
- [ ] Monitor shows the fader, motion and button values as they are moved.
- [ ] With the 8mu still on the Cardputer's port, connect a Workshop Computer on the other
      side of a hub: the card writer still finds it. (Or note what the hub does.)

The header shows **HOST** in green when a Computer is ready to be written, and amber when
something else is plugged in.

Keys are the Bay Mud app's: `;` and `.` move up and down, Enter opens, `` ` `` or Del goes
back, Tab changes page. Fn+b, or Flash mode on the System page, restarts the Cardputer
into its own flasher. With Bay Mud on the board too, Fn+`` ` ``, or Back to Bay Mud on the
System page, restarts into it after a confirm
([Two firmwares on one board](#two-firmwares-on-one-board)). Fn+h shows a QR code that
opens this firmware's manual.

## Start-up screen

![The start-up animation](images/cards-splash.gif)

After 0.6 seconds of black, the bottom of a Workshop Computer panel comes up: its six
LEDs, the card slot, the gold traces and a screw. A program card drops in from the top and
clicks home with its top still showing, the panel through the hole in it. Then the LEDs
come on one at a time, flash together, and settle on the panel's own pattern. That takes
1.4 seconds. Then **Press any key** pulses under the panel, and the splash waits for a
key, which only dismisses it and doesn't reach the page underneath. "Press any key" on the
System page turns the wait off; the splash then closes by itself 0.3 seconds after the
animation, or after 4 seconds when there are errors to read along the bottom. Where the
real panel has its Workshop Computer wordmark, the splash writes Workshop Cardputer in the
firmware's own font. Nothing on it is Bay Mud's.

The art is in `firmware/components/cards/src/workshop_splash_art.h`, made by
`host/tools/make_workshop_splash_art.py` (it needs Pillow). It crops the bottom of the
panel from `assets/Standalone_computer_rev1.svg` and turns it, and the card from
`assets/88-blank.svg`, into 4-bit pixel art. It leaves out the LEDs, which the splash
draws so it can light them, and the wordmark. The card is turned upright, with its label
hole top left, as it goes into the slot. Run it from `host/`:

```bash
python3 -I tools/make_workshop_splash_art.py ../firmware/components/cards/assets/Standalone_computer_rev1.svg ../firmware/components/cards/assets/88-blank.svg ../firmware/components/cards/src/workshop_splash_art.h preview.png
```

The motion is in `components/cards/src/splash.cpp`. `make ui` renders it as
`cards_splash_t0000.png` to `cards_splash_t1600.png`, a frame every 50ms.

Both SVGs are Music Thing Modular's, from the
[Workshop_Computer](https://github.com/TomWhitwell/Workshop_Computer) repository
(`tools/sitegen/assets/program_cards/`). That repository has no license file, so check
with Music Thing Modular before releasing a build that shows them
(`firmware/components/cards/assets/README.md`).

## What's in the slot?

On the Computer page, with a Computer waiting for a card and a card in its slot, "What's
in the slot?" names the card. The site publishes a fingerprint for every firmware it
lists, the SHA-256 of the first 16KB of the card, in `fingerprints.json`. The Cardputer
reads those 16KB back, which changes nothing on the card, and looks the hash up.

It says so when the card holds something the site doesn't list, such as your own build or
an older version, and when nothing came back but empty space, which is how both a blank
card and an empty slot read.

## WiFi

With WiFi, the Cardputer needs no computer at all: it fetches the catalogue itself, and
each firmware the first time it's wanted.

- **Join a network** on the Network page lists what's in range, strongest first. Looking
  turns the radio on, and "Turn WiFi off" appears on the page while it is. Pick
  one and type its password; Shift gives the symbols on the keycaps. The password shows as
  it's typed. A network that has worked is remembered, and joined again by itself when
  something needs the internet.
- **Update the catalogue** asks the site whether it has a newer `cards.json` and fetches
  it if so, then reads it in. When nothing has changed it says so in a moment, without
  fetching anything.
- **Fetching a firmware**: on a card's page, Enter on a firmware that isn't on the SD card
  asks to fetch it. It's checked against the catalogue's SHA-256 as it arrives and only
  kept if it matches. Then Enter on it writes it, as for one that was already there.

WiFi is off until something asks for it, and turns off again while a card is written. A
write wants the memory, and has no use for the radio.

The `` ` `` key cancels text entry, so a password with a backtick or a `~` in it can't be
typed.

The WiFi code follows M5Stack's own Cardputer-ADV firmware
([M5Cardputer-UserDemo](https://github.com/m5stack/M5Cardputer-UserDemo/tree/CardputerADV),
`main/hal/hal.cpp`): the same start-up sequence, the same blocking scan sorted by signal,
and ESP-IDF's default WiFi settings. It adds what Espressif's station example has and
M5Stack's leaves out, a few retries and a reason when a join fails. Downloads follow
Espressif's `esp_http_client` example, checked against the built-in certificate bundle.
The settings are in `firmware/sdkconfig.defaults.cards`, and deliberately don't trim
WiFi's memory until the board has shown what it uses.

## Building

From `firmware/`:

```bash
pio run -e cards -t upload
```

| Build | What it is |
|---|---|
| `cards` | Workshop Cardputer. The USB port is a host, so there are no logs |
| `cards-diag` | The same with the USB host left out, so the chip's serial port stays up for logs. It can't write a card |

Both go in the board's second app slot and start there, next to Bay Mud if it's on the
board and on their own if it isn't. It keeps its settings apart from the Bay Mud app's
(NVS namespaces `cards` and `baymud`), so neither loses the other's.

## Two firmwares on one board

The board's 4MB for firmware is split into two app slots, so Bay Mud and Workshop
Cardputer can both be on it, each taking only its own memory:

| Slot | Offset | Size | Holds |
|---|---|---|---|
| `factory` | `0x10000` | 2MB | Bay Mud, and the bring-up builds |
| `ota_0` | `0x210000` | 2MB | Workshop Cardputer |

`otadata` says which one starts: blank starts `factory`, anything else `ota_0`. Everything
else in `firmware/partitions.csv` is where it was before the split, so settings, presets
and projects survive it.

From the keyboard it feels like a fourth mode:

| In | Goes to the other with | And when the other isn't on the board |
|---|---|---|
| Bay Mud | Its mode menu (Fn+`` ` ``): a fourth row, Workshop Cardputer | No fourth row |
| Workshop Cardputer | Fn+`` ` ``, or Back to Bay Mud on the System page | Neither does anything, and the row isn't there |

Both ask first. Choosing it checks the other firmware's whole image and points `otadata`
at its slot, then restarts. A damaged image gets "Can't start ..." and nothing changes.
The boot choice is kept in flash, so the board comes back in the same firmware after a
power cycle.

There's always a way out of either:

- **Fn+b** restarts either one into the flasher.
- **Holding `` ` `` at power-on** opens Bay Mud's mode menu in Bay Mud. In Workshop
  Cardputer it restarts straight into Bay Mud, before the SD card, WiFi or USB are started,
  so it works even when Workshop Cardputer can't get through start-up.
- **Uploading `app`** writes `otadata` blank, so the board starts in Bay Mud whatever was
  chosen before.

How the uploads know where to go: PlatformIO sends every build to `ota_0` once the table
has one, so `firmware/upload_slot.py` gives the upload its own offset, from
`custom_app_slot` in `platformio.ini` (`factory` unless it says otherwise). A `factory`
upload writes `otadata` blank, as before; an `ota_0` upload writes it pointing at
`ota_0`, so the firmware just uploaded is the one that starts. Neither writes the other
slot, `nvs` or `storage`. The web flasher in `web/` follows the same rules, and can
write both at once (README, "Web flasher").

The code: `firmware/components/platform/src/firmware_slot.cpp` finds the other slot and
whether it holds the other firmware; each firmware's system model (`main/app/board_system.cpp`,
`main/cards/cards_system.cpp`) gives the other's name, since each knows which slot it
lives in. Brightness is kept by each firmware separately.

Each image carries its firmware's name, from `project()` in `firmware/CMakeLists.txt`:
`bay_mud`, `workshop_cardputer`, or `baymud_bringup` for the bring-up builds. Each
firmware offers the other only when the other slot holds an image with the other's name.
Without that, a board that had Workshop Cardputer before the split still has it in
`factory`, and Workshop Cardputer offered it as Bay Mud. Images built before 16 November
2026 are all named `baymud_cardputer`, so neither firmware offers one: flash both again
to switch between them.

This doesn't make room for Bluetooth MIDI, which has to be in the same image as the mode
it serves. One image per mode might: see [issue 2](https://github.com/philmillman/cardputer-suite/issues/2).

## How it's built

| Part | Where | What it does |
|---|---|---|
| `cards` component | `firmware/components/cards` | The UF2 check, the boot protocol, the writer and the screens. No hardware, so the desktop tests run all of it |
| USB link | `firmware/components/platform/src/usb_picoboot.cpp` | Finds a Computer in its boot ROM and carries the writer's transfers |
| USB host | `firmware/components/platform/src/usb_host_start.cpp` | Installs the one USB host and its daemon; the card writer and MIDI host each register a client |
| 8mu | `firmware/components/cards/src/eightmu.cpp` | Its config protocol, and the watcher that asks for and parses the current bank |
| The firmware | `firmware/main/cards` | Start-up, settings, and the task that runs a write while the screen keeps drawing |
| Keyboard | `firmware/main/cards/cards_keyboard.cpp` | Finds out which Cardputer it's on, and reads its keyboard |

## Original Cardputer

Workshop Cardputer runs on the original Cardputer too. Bay Mud, Sistra Cardputer and Clackputer don't:
they need the ADV's codec and motion sensor. The two boards have the same chip, screen, SD
card, battery pin and USB port. Only the keyboard differs:

- **ADV:** a TCA8418 keypad controller on I2C (GPIO8 and GPIO9), with the ES8311 codec.
- **Original:** no I2C bus. GPIO8, GPIO9 and GPIO11 pick one of eight lines through a
  74HC138, and GPIO13, 15, 3, 4, 5, 6 and 7 read the keys on it.

At start-up `wscards::Keyboard` probes I2C for the TCA8418 and the codec. If either
answers, it's an ADV and `platform::Keyboard` reads the TCA8418 as before. If neither does,
it frees the I2C bus and `platform::MatrixKeyboard` scans the matrix each time it's polled,
counting a change once two scans in a row agree. The matrix's wiring comes from M5Stack's
M5Cardputer library (`IOMatrix.cpp`, MIT). One image does for both boards.

With no working keyboard, the splash doesn't wait for a key, so it can't get stuck on
**Press any key**.

The Computer's boot ROM speaks PICOBOOT, the same protocol the Workshop Computer site's
flasher and `picotool` use. The command layouts follow that flasher's `picoboot.js` (MIT,
Piers Finlayson).

The desktop tests run the writer against a pretend boot ROM (`host/tests/fake_picoboot.h`)
that refuses anything out of order. The pretend ROM follows the real one's source
(`pico-bootrom-rp2040`) where that was read: the command layouts, the one-byte answer
after a read, and an erase that never finishes when the slot is empty. On the board an
empty slot is reported as no card, though which of the two ways it got there wasn't
noted. Whether a 2MB card really repeats itself past 2MB is still to be seen.

## Why it's a separate firmware

Workshop Cardputer could be a fourth mode of the Bay Mud app, since nearly all of it is
in shared components. It isn't, because of what WiFi costs the modes that never use it.
Measured on 13 November 2026:

| The Bay Mud app, built three ways | Internal RAM the image takes | Extra |
|---|---|---|
| As it is | 200KB | |
| With WiFi, HTTPS and the Computer's USB link linked in, never run | 249KB | 50KB |
| The same, with WiFi's speed-ups, access point, enterprise and IPv6 support off | 231KB | 31KB |

That's taken from every mode's free memory, whether or not the mode starts WiFi. About
27KB of the 50KB is WiFi code kept in RAM for speed, and the rest is data its libraries
hold from the start.

| Free memory in the app as it is, from its own log | While running | Lowest since start-up | Biggest block |
|---|---|---|---|
| Guitar Synth | 66KB | 40KB | 21KB |
| Sequencer | 61KB | 30KB | 21KB |

Start-up is the tight moment. With 50KB less, both modes would run out before they were
up. With 31KB less, the Sequencer still would, and Guitar Synth would have 9KB left at
its lowest. So one image needs 30 to 50KB found in the audio modes first, which is the
same wall Bluetooth MIDI met (`docs/bluetooth-midi-notes.md`).

The way round it that keeps the feel of a fourth mode is two images in two app slots,
with the mode menu restarting into the other one, so neither pays for the other's memory.
That's [Two firmwares on one board](#two-firmwares-on-one-board).

The builds for this are on the local branch `claude/cards-mode-memory-experiment`, not
for merging.

## Two-firmware checks on the board

Run on 15 November 2026 on the Bay Mud Cardputer, a board flashed before the split:
`app` uploaded first, then `cards`. Switching works both ways. The last two checks
weren't run.

- [x] Upload `app` to a board flashed before the split: settings, presets and projects
      are all still there, and the mode menu has only its three modes while `ota_0` is
      empty.
- [x] Upload `cards` after it: Workshop Cardputer starts, and its WiFi network is
      remembered.
- [x] Bay Mud's mode menu has four rows, all readable, and the fourth asks before
      restarting into Workshop Cardputer.
- [x] Workshop Cardputer: Fn+`` ` `` and Back to Bay Mud both ask, and Yes starts Bay Mud
      in the mode used last.
- [x] Power off and on after each way: the board comes back in the firmware it was in.
- [x] Hold `` ` `` at power-on in Workshop Cardputer: Bay Mud starts.
- [x] Fn+b reaches the flasher from both.
- [ ] Upload `app` again with Workshop Cardputer chosen: Bay Mud starts, and the mode
      menu still has the fourth row.
- [ ] A board with only Workshop Cardputer on it (erase, then upload `cards`): it starts,
      and offers no way to Bay Mud.

From the web flasher, on 16 November 2026, with the build that names each firmware:

- [x] Workshop Cardputer only, onto the Workshop board, which still had a Workshop
      Cardputer in `factory` from before the split: it restarts into Workshop Cardputer by
      itself, and Fn+`` ` `` doesn't offer that old image as Bay Mud.
- [x] Both, onto the same board: it starts in Bay Mud, and switching works both ways.
- [x] Both, onto the Bay Mud board: switching works both ways again.

## First board run, 13 November 2026

The logging build (`cards-diag`) first, for its serial log, then the full build with a
Workshop Computer.

**The cable that worked:** a USB-C to A cable from the Cardputer, into an OTG adapter at
the Computer's end. A plain C-to-C cable hasn't been tried.

**The Computer powers the Cardputer over that cable.** With the Cardputer's side switch
off, which disconnects its battery, it kept running from the Computer's USB port. The
Computer's own documentation gives that port about 150mA before it draws too much from
the module's voltage regulator. What the Cardputer takes from it hasn't been measured,
with the switch off or with its battery charging from the port, and WiFi is the hungriest
thing it does. Nothing went wrong in this run, but until the current has been measured,
treat it as unknown whether this is inside what the Computer is meant to give.

With the switch off, the System page's Battery row read 4.15V. That's the voltage
arriving after the Cardputer's diode, not a current. It reads the same 4.15V from a Mac,
through an OTG adapter and through a plain C-to-C cable, so the Computer's port gives the
Cardputer what a computer's does, and there's no sign in the voltage of it being
overloaded. The current still hasn't been measured.

The reading also shows the battery icon can't tell "switched off, on USB" from a battery
on this board. It looks for a reading over 4.3V, a level taken from the schematic and
never measured, and 4.15V is where a full battery sits. So with the switch off the header
shows a nearly full battery, not the plug, in both firmwares.

**Written and running:** MLRws (a 240KB file) and The Bells (2.7MB), both picked from the
catalogue on the Cardputer, both fetched over WiFi. The Computer was found in its boot
ROM with the empty-slot steps, and each card was erased, written, read back and started.
So the boot protocol as taken from the site's flasher holds on the real ROM, including a
card put in after the Computer was already waiting.

**From the logging build's log:**

| What | Result |
|---|---|
| WiFi scan and join | Joined first try at -28dBm |
| Catalogue, 3.29MB | Fetched in 11 seconds, about 300KB/s, certificate checked |
| Reading the catalogue into the index | 148 cards, 157 firmwares, about 4 seconds |
| A 240KB firmware | Fetched in about 1 second, hash matched |
| A 1.9MB firmware | Fetched in about 8 seconds, hash matched |

| Memory, logging build (no USB host) | Free |
|---|---|
| Before WiFi starts | 210KB, biggest block 147KB |
| WiFi on and joined | 160KB |
| Lowest during the catalogue update | 99KB |
| Lowest during a firmware fetch | 90KB |

WiFi takes about 48KB, and an HTTPS download another 60 to 70KB at its peak. The worker
task had 6.9KB of its 12KB stack spare at its lowest, so a TLS handshake uses about 5.4KB
of it. The check before WiFi starts, for 110KB free and a 32KB block, passed with room to
spare.

| Memory, full build, from its System page | Free | Lowest so far | Biggest block |
|---|---|---|---|
| WiFi off | 185KB | 165KB | 120KB |
| WiFi off, later | 185KB | 177KB | 124KB |
| WiFi joined | 136KB | 133KB | 72KB |

WiFi costs the same 49KB as on the logging build, and the USB host accounts for the other
25KB against the logging build's 210KB. No reading was taken during a fetch on the full
build; going by the logging build's 70KB dip, it would leave about 65KB. WiFi's buffers are left at ESP-IDF's defaults, since nothing
here says they need trimming.

**How it fails, on the full build:**

- **Empty slot:** starting a write with nothing in the slot says there's no card.
- **Cable pulled during a write:** the write stops. With the cable back in, Enter writes
  the card successfully, without resetting the Computer.
- **What's in the slot:** MLRws, put in with the Computer waiting in its boot ROM, was
  named correctly.

No crash or restart in either build.

## Phase 6 checks on the board

- [ ] Three cards written from the catalogue are each named correctly. (One so far:
      MLRws.)
- [ ] A card holding your own build says it isn't a listed card.
- [ ] An empty slot says blank, or no card. Note whether it's quick, or whether the
      Computer has to be reset afterwards.
- [ ] After looking, a write to the same card still works without replugging.

## Phase 5 checks on the board

Use `cards-diag` for the logs (it has no USB host, so it can't write a card), then
`cards`.

- [x] Join a network: the list shows, the password types with its symbols, it joins, and
      the Network page shows its name. A wrong password says so; so does a network that
      has gone.
- [ ] After a restart, Update the catalogue joins the remembered network by itself.
- [x] Update with no catalogue on the SD card: it fetches about 3MB and the Cards page
      fills. Update again: "Already up to date", quickly.
- [x] Fetch a small firmware from a card's page, then write it to a card.
- [x] Fetch a big one, a few megabytes: note how long it takes.
- [x] From the `cards-diag` log: free memory before WiFi starts, the lowest it reaches
      during an update and a fetch, and the worker's spare stack. These decide whether
      `sdkconfig.defaults.cards` needs to trim WiFi's buffers, and whether the memory
      check before WiFi starts (110KB free and a 32KB block, a first guess) is right.
- [ ] In `cards`, with a Computer plugged in and ready: HOST stays green while WiFi is on,
      and a write works straight after a fetch.
- [ ] Pull the SD card during a fetch, and switch the router off during one: each fails
      with a message, leaves no half file behind, and the next fetch works.

## Phase 4 checks on the board

With an SD card filled by `fetch_cards.py`:

- [ ] First start: the Cards page shows "Reading the catalogue" with a bar. Note how long
      it takes. The second start goes straight to the list.
- [ ] The list scrolls smoothly through all the cards, and the squares match what's on
      the SD card.
- [ ] A letter jumps to a card. `,` and `/` move a screenful.
- [x] Space goes from all cards, to those on the SD card, to those not on it, and back.
- [ ] The list starts A to Z. `=` lists the newest first and keeps the selected card; again goes back.
- [ ] A card fetched from its page leaves "Not on SD", and the counts change.
- [ ] A card's page reads well, and About scrolls.
- [x] A catalogue card writes to a real card and runs.
- [x] System page: free memory with the catalogue open.

## Phase 2 checks on the board

These were the ones that decided whether the approach works at all, and it does: the
link and a write are ticked below. The rest are how it fails, and writing your own files.
Flash `cards`, with a small `.uf2` in `wscards/local` on the SD card. Simple MIDI from the
Workshop Computer repo is a good one.

Cable first: measure before trusting it.

- [ ] With the OTG adapter and A-to-C cable that worked for the H4MIDI: no voltage on the
      Cardputer's side of VBUS that shouldn't be there, and nothing gets warm. (The link
      and two writes worked with an OTG adapter at the Computer's end and a C-to-A cable,
      and the Computer powers the Cardputer over it. The current hasn't been measured.)
- [ ] Measure what the Cardputer draws from the Computer's port, with its switch off and
      with its battery charging, WiFi on and off, against the port's 150mA.
- [x] Switch off, plugged into a computer or charger: note the Battery row's voltage, to
      compare with the 4.15V it reads from the Workshop Computer. (The same 4.15V from a
      Mac, with an OTG adapter and with a C-to-C cable.)
- [ ] Only then a plain C-to-C cable. A Rev 1.1 Computer senses which end is the host and
      may put 5V on the cable. Note what VBUS reads and whether the Cardputer's battery
      icon changes.

Then the link:

- [x] Empty slot, tap reset, plug in: the header's HOST goes green and the Computer page
      says it's ready.
- [ ] A Computer running a card, plugged in: HOST is amber or grey, never green.

Then a write:

- [ ] Files, Enter on the file: the steps show, then "Computer found".
- [x] Card in, Enter, Yes: it writes, checks the card, and the Computer starts the new
      firmware.
- [x] The same with the slot left empty: it should say there's no card within about three
      seconds. Note what it says and how long it took. (It says there's no card. How long
      it took wasn't noted.)
- [ ] A firmware bigger than 2MB on a 2MB card: it should stop at once saying the card is
      too small.
- [x] Pull the cable during a write: it fails cleanly. Start again from the empty slot and
      the second write succeeds. (Plugging the cable back in and pressing Enter was
      enough.)
- [ ] Tab during a write does nothing.
- [x] System page: note free memory, the lowest it has been, and the biggest block.
- [ ] Fn+b restarts into the flasher, and the Bay Mud app flashes and runs with its
      settings intact.
