# Cardputer Suite

[![Flash it in your browser](https://img.shields.io/badge/flash-in%20your%20browser-8a4baf)](https://cardputer.philmill.dev)
[![Tests](https://github.com/philmillman/cardputer-suite/actions/workflows/test.yml/badge.svg)](https://github.com/philmillman/cardputer-suite/actions/workflows/test.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Four firmwares for the [M5Stack Cardputer-ADV](https://docs.m5stack.com/en/core/Cardputer-Adv),
built on the same drivers and the same UI, and flashed from a browser at
[cardputer.philmill.dev](https://cardputer.philmill.dev). Workshop Cardputer also runs on
the original Cardputer.

| [Bay Mud](#bay-mud) | [Workshop Cardputer](#workshop-cardputer) | [Sistra Cardputer](#sistra-cardputer) | [Clackputer](#clackputer) |
|---|---|---|---|
| Guitar synth, MIDI sequencer and LFOs | Writes Workshop Computer program cards and edits an 8mu | Portative sampler and step sequencer | Buttons and latches, looped live |
| [Manual](docs/bay-mud-manual.pdf) · [Flash it](https://cardputer.philmill.dev/?firmware=baymud) | [Manual](docs/workshop-manual.pdf) · [Flash it](https://cardputer.philmill.dev/?firmware=workshop) | [Manual](docs/sistra-manual.pdf) · [Flash it](https://cardputer.philmill.dev/?firmware=sistra) | [Manual](docs/clackputer-manual.pdf) · [Flash it](https://cardputer.philmill.dev/?firmware=clackputer) |

## Bay Mud

[![Bay Mud](https://img.shields.io/github/v/release/philmillman/cardputer-suite?filter=bay-mud-v*&label=release)](https://github.com/philmillman/cardputer-suite/releases?q=bay-mud&expanded=true)

![Bay Mud's start-up: the red skull opens and the logo flies out](docs/images/splash.gif)

A synth, sequencer and LFO firmware, with three modes used one at a time:

- **Guitar Synth:** a six-voice synth played from a Fishman TriplePlay, one voice per
  string. It has factory and user presets, macro knobs and effects (drive and grit among
  them), two LFOs and four
  modulation routes per preset (tilt the board or shake it to play them), MIDI learn, and
  program change. A [preset editor](https://cardputer.philmill.dev/presets/) on the website changes
  every setting and plays it in the browser; presets reach the board on the SD card.
- **Sequencer:** an 8-track polyphonic MIDI sequencer with arps, MIDI effects, step entry
  and live recording, playing the internal synth or external gear through synth profiles.
- **LFO:** 16 LFOs and envelopes sent to CCs on external gear, free-running or synced to
  MIDI clock, with a scope. It reads CC charts and ready-made setups for 17 devices from
  the SD card, and never sends a CC that would save, erase or reset the device. Whole rigs
  save to the SD card as projects.

| Guitar Synth | Sequencer | LFO |
|---|---|---|
| ![Perform page](docs/images/screen-synth-perform.png) | ![Patterns page](docs/images/screen-seq-patterns.png) | ![Slots page](docs/images/screen-lfo-slots.png) |

The board starts in the mode used last, and the mode menu (Fn+`` ` ``) switches modes. At
start-up, a red skull's lid cracks open and the Bay Mud logo flies out, while a
synthesized voice sings its name. USB MIDI works as a device and as a host.

DIN MIDI, in and out, is currently supported through an
[M5Stack Unit MIDI](https://share.google/B21epg5iuBuKpO2yM) on the Grove port, with the
Grove switch set to +5VOUT. The Sequencer and LFO modes send to USB and DIN together,
clock included.

## Workshop Cardputer

[![Workshop Cardputer](https://img.shields.io/github/v/release/philmillman/cardputer-suite?filter=workshop-cardputer-v*&label=release)](https://github.com/philmillman/cardputer-suite/releases?q=workshop-cardputer&expanded=true)

![Workshop Cardputer's start-up: a program card drops into a Workshop Computer](docs/images/cards-splash.gif)

Writes firmware to the program card in a Music Thing Modular
[Workshop Computer](https://github.com/TomWhitwell/Workshop_Computer), over USB, with no
laptop. It knows every card in the Workshop Computer's catalogue, fetches their firmware
over WiFi, and writes it to the card in a Computer's slot. It also writes your own `.uf2`
files from the SD card. Every write is checked first, read back afterwards, and the
Computer is restarted into the new firmware. You can give each card stars and keep a note
on it, to remember what you've tried; both are plain text on the SD card, so notes can be
written on a computer too.

Its 8mu page edits a Music Thing Modular 8mu over the same USB port: the current bank's
fader and accelerometer channels and CCs, the four buttons, and the device options, for
both USB and TRS. It writes the changes to the 8mu and reads them back to check, monitors
what the 8mu sends, and saves or restores all eight banks on the SD card.

It runs on the original Cardputer as well as the ADV, and finds out which one it's on at
start-up. On the original, flash Workshop Cardputer on its own: the other firmwares need
the ADV.

| Cards | A card | Writing |
|---|---|---|
| ![The Cards page: the catalogue](docs/images/screen-workshop-cards.png) | ![A card's page: its maker, version and firmware](docs/images/screen-workshop-card.png) | ![Writing a card, 40% done](docs/images/screen-workshop-writing.png) |

## Sistra Cardputer

[![Sistra Cardputer](https://img.shields.io/github/v/release/philmillman/cardputer-suite?filter=sistra-cardputer-v*&label=release)](https://github.com/philmillman/cardputer-suite/releases?q=sistra-cardputer&expanded=true)

![Sistra Cardputer's start-up: Sistra's logo, with rings rippling out](docs/images/sistra-splash.gif)

A portative sampler made for [Sistra](https://sistra.bandcamp.com/): sixteen tracks of
samples, tight enough for drum hits and long enough for loops, pads and drones, in the
colours of Sistra's records.

- **Samples** come from `/samples` on the SD card, or the built-in mic, and play from a
  6.7MB pool in flash, about 109 seconds, all sixteen tracks at once.
- **A step sequencer** places every hit on its exact sample. Each step can lock any of its
  sound's settings, with swing, ratchets, nudges and chance.
- **Each sound** has trimming down to 5ms, cropping to a new file, loops, an envelope, a
  filter, choke groups, and sends to a delay and a reverb.
- **Modulation:** an LFO per sound on pitch, cutoff, level or start, a filter envelope,
  velocity to cutoff, and the board's tilt; a shake can stutter a track. Drive and grit on
  the whole mix.
- **Recording** from the mic or from Sistra's own output, for resampling.
- **USB MIDI:** it follows MIDI clock, and notes play its tracks.

| Patterns | Steps | Sound |
|---|---|---|
| ![The Patterns page: sixteen tracks playing](docs/images/screen-sistra-patterns.png) | ![The Steps page: a hi-hat with a ratchet](docs/images/screen-sistra-steps.png) | ![The Sound page: a texture with a ping-pong loop](docs/images/screen-sistra-sound.png) |

It has its own flash layout, so it goes on a board by itself.

## Clackputer

[![Clackputer](https://img.shields.io/github/v/release/philmillman/cardputer-suite?filter=clackputer-v*&label=release)](https://github.com/philmillman/cardputer-suite/releases?q=clackputer&expanded=true)

![Clackputer's start-up: an upside-down anchor presses down like a key and springs back](docs/images/clackputer-splash.gif)

A percussion instrument made of keys, buttons, knobs and latches, from Josh Comeau's
[button-sounds](https://github.com/joshwcomeau/button-sounds). There's no step sequencer:
you play the keyboard into eight loops and build them up as they go round.

- **The keyboard** is 26 pads. A key going down plays a button's press, and coming up its
  release. There are six kits, accents, rolls, and a pitched mode.
- **Eight loops**, each worked by one number key like a looper pedal, with overdubs and
  undo. The first sets the tempo and the others fit it, or keep their own length.
- **Quantized or not:** hits stay where you played them, or snap to a grid as you play.
- **Each loop has** a volume, filter, resonator, drive, grit, echo and reverb sends, and its
  own chance, direction and speed.
- **On everything:** echo, reverb, drive, grit, a filter sweep, and held stutter, tape stop,
  reverse and half speed, with tilt and shake to play them.
- **USB MIDI:** clock and notes, in and out, each with its own switch.

| Loops | A loop | Mixer |
|---|---|---|
| ![The Loops page: eight rings, five of them playing](docs/images/screen-clackputer-loops.png) | ![A loop's page: its filter and resonator](docs/images/screen-clackputer-loop.png) | ![The Mixer page: eight faders](docs/images/screen-clackputer-mixer.png) |

It has its own flash layout, so it goes on a board by itself. It
[runs in the browser](https://cardputer.philmill.dev/sim/?fw=clack) too.

## Sharing a board

Bay Mud and Workshop Cardputer can both be on a board, one per app slot, and each
restarts into the other from its own menu (Fn+`` ` ``). Neither touches the other's slot,
settings or files.

Sistra Cardputer has the board to itself: its sample pool takes the flash the other two
share. Flashing it replaces both of them, and Bay Mud's presets and projects; flashing
them back gives them a fresh start.

Clackputer has the board to itself too, since its sounds are part of the firmware. Flashing
it replaces whichever firmwares are there, but Bay Mud's presets and projects stay in flash
for when you flash it back.

Everything on the SD card survives either way. So do settings, each firmware's in its own
NVS namespace, unless you flash a single image with esptool (below).

## Flashing

[![Flash it in your browser](https://img.shields.io/badge/flash-in%20your%20browser-8a4baf)](https://cardputer.philmill.dev)

The easiest way is the web flasher at
[cardputer.philmill.dev](https://cardputer.philmill.dev), in Chrome or Edge. Tick Bay Mud,
Workshop Cardputer or both, or Sistra Cardputer or Clackputer on its own, put the board in download
mode, and flash. The manuals are there too, as web pages and PDFs.

To put a board in download mode, press Fn+b on a running board, or switch it off and hold
G0 while plugging in USB. [docs/bringup.md](docs/bringup.md#flashing) has the full steps.

Each firmware's versions are also [GitHub releases](https://github.com/philmillman/cardputer-suite/releases),
tagged with the firmware's name (`workshop-cardputer-v0.4.0`), each with a zip of its
images, a README with the `esptool.py` command that writes them, and the licences.

For M5Burner, Launcher, esptool or any other tool that takes one file, each release also
has the firmware in one image written at 0x0 (`bay-mud-0.4.0.bin`), and the flasher page
has them under [Download the files](https://cardputer.philmill.dev/#downloads):

```bash
esptool.py --chip esp32s3 write_flash 0x0 bay-mud-0.4.0.bin
```

Each one has its app in the board's first slot, where Launcher installs from. So
Workshop Cardputer's goes in Bay Mud's place (the zip and the web flasher keep the two
side by side), and Sistra Cardputer's has a smaller sample pool, about 97 seconds, that
fits beside Launcher.

Written with esptool, a single image clears the settings of every firmware on the board,
because it covers the `nvs` partition. The web flasher and the zip keep them. Bay Mud's
presets and projects and Clackputer's songs are past the end of the Bay Mud, Workshop
Cardputer and Clackputer images, so those three leave them alone.

## The SD card

All but Clackputer read things off the microSD card: Bay Mud its LFO device charts in `/midi`,
Sistra Cardputer its samples in `/samples`, and Workshop Cardputer its cards in `/wscards`
and 8mu backups in `/8mu`.
The SD card page at [cardputer.philmill.dev/sd](https://cardputer.philmill.dev/sd/) fills
them from a card reader, in Chrome or Edge, writing straight to the card:

- **Bay Mud:** the device charts and setups in this repo's `midi/`, and any other chart from
  [pencilresearch/midi](https://github.com/pencilresearch/midi), within the board's limits.
- **Sistra Cardputer:** converts WAV, AIFF, FLAC, MP3, OGG or M4A files, or whole folders, to the 16-bit mono at 32kHz,
  24kHz or 16kHz its pool holds, with silence trimmed.
- **Demo projects:** a song for Bay Mud's Sequencer on its internal synth, and a beat for
  Sistra Cardputer made from public domain recordings.
- **Workshop Cardputer:** the catalogue, and the firmware of the cards you tick, checked
  against their hashes. `host/tools/fetch_cards.py` does the same from the command line.
- **8mu backups:** `8mu/backup.8mu` holds all eight banks saved from the 8mu page.

## Building

[![Tests](https://github.com/philmillman/cardputer-suite/actions/workflows/test.yml/badge.svg)](https://github.com/philmillman/cardputer-suite/actions/workflows/test.yml)

Needs PlatformIO, which downloads ESP-IDF and the compiler itself. Run from `firmware/`.

| Firmware | Build | Upload |
|---|---|---|
| Bay Mud | `app`; `app-release` is USB MIDI only | `pio run -e app -t upload`: to the first slot, and starts there |
| Workshop Cardputer | `cards`; `cards-diag` keeps the serial port for logs | `pio run -e cards -t upload`: to the second slot, and starts there |
| Sistra Cardputer | `sistra`; `sistra-release` is USB MIDI only | `pio run -e sistra -t upload`: with its own partition table |
| Clackputer | `clack`; `clack-release` is USB MIDI only | `pio run -e clack -t upload`: with its own partition table |

`bringup`, `diag` and `release` build the hardware test page from
[docs/bringup.md](docs/bringup.md). After adding a source file, clean first
(`pio run -e <build> -t clean`), or the link can miss it.

GitHub Actions runs the desktop and web tests on each pull request and push to `main`
(`.github/workflows/test.yml`), each set only when something it reads has changed. The
firmware is built when a release is made, below. To build it on GitHub without releasing,
run the Firmware workflow (`.github/workflows/firmware.yml`) from the Actions tab: it
keeps the images and `firmware.elf` as the run's artifacts, builds only the releases named
in "Only these releases" if any are, and "Every build" builds the debug and bring-up
builds too.

## Releasing

Each firmware has its own version, and its own releases. To release one:

1. Set its new version in `firmware/components/ui/include/ui/version.h` (`kBayMudVersion`,
   `kWorkshopVersion`, `kSistraVersion` or `kClackputerVersion`), add its section to the top of the changelog in
   `web/src/changes/index.html`, with the firmware's release name and the version as its id
   (`id="bay-mud-v0.3.1"`, `id="workshop-cardputer-v0.4.1"`, `id="sistra-cardputer-v0.3.1"`,
   `id="clackputer-v0.1.0"`),
   and point the flasher's "New in" line at it. `make -C host test` checks they agree.
2. Merge it to `main`.

When a push to `main` changes `version.h`, the Release workflow
(`.github/workflows/release.yml`) looks for each firmware's version among the releases. For
each one that's new, it runs the tests, builds that firmware, and publishes
`workshop-cardputer-v0.4.1` (say) at that commit: `workshop-cardputer-0.4.1.zip`,
`workshop-cardputer-0.4.1.bin` (everything in one image written at 0x0, made by
`single_files()` in `web/build.py`) and `SHA256SUMS.txt`, with the changelog section as its
notes. Only the new firmwares are
built, though Workshop Cardputer needs Bay Mud's build too: its zip has Bay Mud's
bootloader and partition table. A version that's already released is skipped, so the
workflow can also be run by hand, say to retry one that failed.
`python3 -I web/build.py --release out` makes the same files on this computer, a folder
per firmware; `--only workshop-cardputer` makes just that one, `--builds` prints the
builds a release needs, and `--versions` prints the four versions.

Once a release is published, the workflow deploys the web flasher with it, as below.

## The web flasher

`web/` is the flasher's page, the SD card page in `web/src/sd/`, Bay Mud's preset
editor in `web/src/presets/`, which plays presets with the board's synth built for the
browser (`make -C host synth-web`), and the changelog in `web/src/changes/`. Each firmware has its own version, in
`firmware/components/ui/include/ui/version.h`, which its System page, the flasher and its
manual show. A new build of one changes its version, adds its section at the top of the
changelog (`id="workshop-cardputer-v0.4.0"` and so on), and points the flasher's "New in"
line there; a desktop test checks they agree. The flasher writes the same images to the same places as the uploads
above: the bootloader, partition table and `otadata`, then each chosen firmware in its
slot. It never writes `nvs` or `storage` unless "Erase everything first" is ticked.

To build it, which builds all four firmwares, the manuals and the simulator and puts
everything in `web/dist/` (`--skip-build`, `--skip-manual`, `--skip-sim` and `--skip-synth`
package the last ones as they are):

```bash
python3 -I web/build.py
```

To try it on this computer (Web Serial works on localhost):

```bash
python3 -m http.server -d web/dist 8000
```

The SD card page's and the preset editor's rules (`web/src/sd/sd-lib.js`,
`web/src/presets/preset-lib.js`) have tests, run with Node 22. The preset editor's also try
the synth itself when `make -C host synth-web` has built it:

```bash
node --test "web/tests/*.test.mjs"
```

It goes on Cloudflare with [`cf`](https://developers.cloudflare.com/cf/), as the Worker
and domain in `web/cloudflare.config.ts`, serving `web/dist/` (`web/wrangler.config.ts`
names it). From `web/`, once to install `cf` and once to sign in:

```bash
npm install
```

```bash
npx cf auth login
```

Then each time:

```bash
npm run deploy
```

The Site workflow (`.github/workflows/site.yml`) does this on GitHub: after the Release
workflow publishes a new version, and on a push to `main` that changes the site but no
version. Its flasher carries the released firmwares, the release zips of each version in
`version.h`, rather than images built from the branch, so a page change never ships
firmware that isn't released; `python3 -I web/build.py --skip-build --from-releases DIR`
does the same with zips in `DIR`. The manuals, the simulator and the synth are rebuilt only
when something they're made from has changed, and come from the cache otherwise. It needs the repository secrets `CLOUDFLARE_API_TOKEN`
(a token that can edit the account's Workers and the zone's Workers routes) and
`CLOUDFLARE_ACCOUNT_ID`.

## On a desktop

The components with no hardware in them run on a desktop too: every screen, the synth,
the sequencers, the card writer, the sampler and the looper. Needs clang++ and Python 3. Run from
`host/`:

| Command | What it does |
|---|---|
| `make test` | All four firmwares' tests |
| `make ui` | Every screen of all four, as PNGs in `host/out/ui/`, drawn by the same code as the board, with each splash a frame every 50ms |
| `make render` | WAVs of Bay Mud's synth and sequencer, Sistra playing a made-up kit and a Clackputer song, in `host/out/`; `tools/analyze_wav.py` scans them for clicks and dropouts |
| `make bench` | What the synth and the sampler cost, compared |
| `make adpcm` | Sistra's demo from 16-bit and from ADPCM samples, in `host/out/`, to hear what ADPCM costs |
| `make clack-kits` | Each of Clackputer's kits, in `host/out/` |
| `make sting` | Bay Mud's start-up sound, to `host/out/sting.wav` |
| `make manual` | All four manuals, as PDFs in `docs/` and as web pages for the flasher |

The whole firmwares run on a Mac too, in a window the size of the screen: `make
sim-baymud`, `make sim-sistra`, `make sim-cards` or `make sim-clack`. Each builds its firmware's own
`app_main` and the rest of `firmware/main` with the board's drivers swapped for the
computer's keyboard, sound card, CoreMIDI and folders, so start-up, saving, the engines and
mode changes all run as on the board. It needs SDL2 (`brew install sdl2`);
[host/sim/README.md](host/sim/README.md) has the keys and what it can't check.

The TriplePlay simulator is `host/tools/tripleplay_sim.py`. Sending real MIDI with it
needs `pip install mido python-rtmidi`.

## Layout

| Path | What it holds |
|---|---|
| `firmware/components/platform` | Shared: audio in and out, keyboard, display, USB MIDI, DIN MIDI, SD, battery, firmware slots |
| `firmware/components/ui` | Shared: screens, widgets, themes, key handling, the System pages, with no hardware |
| `firmware/components/midi` | Shared: parsers, USB-MIDI packets, the queue between cores |
| `firmware/components/seq` | Bay Mud's sequencer, arps, MIDI effects, CC modulation and project files; its binary IO and tap tempo are shared |
| `firmware/components/synth` | Bay Mud's voices, effects, presets, macros, TriplePlay input and start-up sound |
| `firmware/components/cards` | Workshop Cardputer's card writer, catalogue and screens, with no hardware |
| `firmware/components/sistra` | Sistra Cardputer's pool, voices, sequencer, recording and screens, with no hardware |
| `firmware/components/clack` | Clackputer's sounds, kits, looper, effects and screens, with no hardware |
| `firmware/main/app` | Bay Mud on the board: start-up, engines, storage |
| `firmware/main/cards` | Workshop Cardputer on the board: start-up, settings, the task that writes a card |
| `firmware/main/sistra` | Sistra Cardputer on the board: start-up, the audio and worker tasks, the pool in flash, SD files |
| `firmware/main/clack` | Clackputer on the board: start-up, the audio and key tasks, songs in flash |
| `firmware/main/bringup.cpp` | The hardware test page |
| `host/` | Tests, the UI and WAV renderers, the benchmark, the manuals, the TriplePlay simulator, the card fetcher |
| `host/sim` | The desktop simulator: stand-ins for ESP-IDF, FreeRTOS and the board's drivers |
| `web/` | The web flasher and the SD card page in `src/`, their tests in `tests/`, and `build.py` to package them with the firmwares, manuals and `midi/` |
| `docs/` | The four manuals, how each firmware works, and the board's hardware notes and bring-up results |
| `profiles/` | An example synth profile, for `/profiles` on Bay Mud's SD card |
| `midi/` | Device CC charts and LFO setups, for `/midi` on Bay Mud's SD card (CC BY-SA 4.0) |
| `demos/` | The demo projects for Bay Mud and Sistra Cardputer, and the Sistra demo's public domain samples, as the SD card page copies them |

## Contributing

Issues and pull requests are welcome; [CONTRIBUTING.md](CONTRIBUTING.md) has how to build
and test a change. To report a security problem, see [SECURITY.md](SECURITY.md).

## License

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

The code is under the [MIT License](LICENSE). Some files in the repo come from elsewhere
and keep their own terms:

- `midi/`: CC BY-SA 4.0, mostly from [pencilresearch/midi](https://github.com/pencilresearch/midi); `midi/LICENSE.txt` has the sources.
- `demos/samples/demo/`: public domain and CC0 recordings, credited in `CREDITS.txt`.
- `firmware/components/platform/src/bmi270_config.inl`: Bosch Sensortec's BMI270 config, BSD-3-Clause.
- `firmware/components/cards/assets/`: Music Thing Modular's Workshop Computer artwork, used with permission; see its README.
- `firmware/components/clack/assets/samples.bin`: made from Josh Comeau's [button-sounds](https://github.com/joshwcomeau/button-sounds), MIT.
- The Bay Mud and Sistra names and logos belong to them and are used with their permission. They aren't covered by the MIT License.
- The nautical artifacts name and anchor aren't covered by the MIT License either.

The firmware images the web flasher writes also contain ESP-IDF, TinyUSB, M5GFX, littlefs and
other libraries; [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists them and their licences.
