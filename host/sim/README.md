# The Cardputer simulator

Runs a firmware on this computer, in a window the size of the Cardputer's screen. It
doesn't emulate the chip. It builds the firmware's own `app_main` and the rest of
`firmware/main` and `firmware/components` for the desktop, and swaps the board's drivers
for the computer's:

| On the board | In the simulator |
|---|---|
| ST7789 screen and backlight | the window, dimmed by the brightness setting |
| TCA8418 keyboard | the computer's keyboard |
| ES8311 codec, speaker and mic | the sound card and microphone, at 32kHz |
| USB MIDI device | CoreMIDI ports named as the board names itself |
| USB host, for writing cards | a pretend Workshop Computer in its boot ROM, plugged in with F1 |
| USB host, for an 8mu | an empty port |
| WiFi | one open network, "This computer", over the computer's own connection |
| SD card at `/sd` | `host/out/sim/sd` |
| NVS, LittleFS and the other partitions | files in `host/out/sim/board` |
| FreeRTOS tasks, queues and semaphores | threads, queues and mutexes |
| a restart | the program starting itself again |

So the screens, the audio engine, the sequencer, saving and loading, and the start-up all
run the same code as on the board. What it can't check is the board's drivers themselves,
timing on the ESP32-S3 (the CPU figures are the computer's), USB MIDI host mode, and with it
reading and writing an 8mu, the original Cardputer's keyboard, DIN MIDI, the radio and the
battery. The heap figures on the Diagnostics pages are made up, like the
board's, since the computer's heap says nothing about the board's.

Only macOS for now, as the MIDI ports use CoreMIDI. It needs SDL2: `brew install sdl2`.

## Running it

From `host/`:

    make sim-baymud     # Bay Mud
    make sim-sistra     # Sistra Cardputer
    make sim-clack      # Clackputer
    make sim-cards      # Workshop Cardputer

The first run makes the SD card in `host/out/sim/sd`, with what a card for these firmwares
has: `midi/` (device charts and setups), `profiles/`, and the demo projects and samples
from `demos/`. Delete it to start the card over, or point at another folder:

    make sim-baymud ARGS="--sd /Volumes/CARDPUTER"

`host/out/sim/board` is the board's flash: settings, presets, projects. Delete it to start
as a newly flashed board. Sistra Cardputer has its own partition table, so it gets a board
of its own, `host/out/sim/sistra-board`, whose `partitions/samples.bin` is the sample pool.
It's held in memory whole, which is what the firmware's mapping of it sees, as the board's
flash cache does. Clackputer's is `host/out/sim/clack-board`, and its sounds are built into it,
as on the board. It starts with no SD card and the microphone closed, since it uses neither.

Bay Mud and Workshop Cardputer share a board, as they do on a real one, so Bay Mud's mode
menu offers to restart into Workshop Cardputer and Workshop Cardputer's System page offers
to restart into Bay Mud. Each starts the other's simulator in its place.

Sistra's Record page records from the computer's microphone, so macOS asks once whether the
terminal may use it. `--no-mic` leaves it closed.

## In a browser

Bay Mud, Sistra Cardputer and Clackputer also run in a browser, built with Emscripten
(`brew install emscripten`). From `host/`:

    make sim-web-serve

builds `host/out/sim-web` and serves it at http://localhost:8765/sim/, as the site has it
(with the manuals too, once `make manual` has made them),
with `?fw=baymud`, `?fw=sistra` or `?fw=clack` picking the firmware. `web/build.py` builds it
into the site's `sim/` too, and those three manuals link to it, each on its own firmware.
It's the same firmware code and the same stand-ins, with the page (`sim/web`) in place of the
window:

| On the desktop | In a browser |
|---|---|
| threads | web workers sharing the module's memory |
| SDL's audio | an AudioWorklet at 32kHz, reading a ring in that shared memory |
| folders under `host/out/sim` | IndexedDB, saved every couple of seconds |
| `make sim-sd` | the same files, packed into the build and copied onto a new card |
| restarting the program | saving, then reloading the page |
| CoreMIDI ports of its own | one of the computer's ports for each way, picked on the page |

Workers sharing memory need a page served cross-origin isolated, with the
`Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`
headers. `sim/web/serve.py` sends them for `/sim/`, and `web/build.py` asks Cloudflare to
for `/sim/*` only, so the rest of the site can still link out. A browser only plays sound after a click or a key,
so the page waits for one before starting the firmware, and again after a restart.

Option and Ctrl are both Fn there, as Ctrl+number and Ctrl+W belong to the browser outside
a Mac. For Clackputer only Ctrl is, since rolls are played with Opt and Alt, which are the left
and right Option. "Start over as a new board" erases the browser's flash and SD card.

A page can't make MIDI ports of its own the way CoreMIDI can, so the page offers the
computer's: pick a MIDI in and a MIDI out, a synth, a keyboard, or a virtual bus (the IAC
Driver on a Mac) to reach a DAW. Picks are kept by port name. Web MIDI works in Chrome and
Edge; Firefox asks to add a site permission first, and Safari doesn't have it.

Sistra's page has "Add samples to the SD card", which puts WAVs from the computer in
`samples/added`. Its Record page records from the microphone, through the same worklet,
once the browser has asked for it. `?mic=0` leaves the microphone alone, and `?mic=tone`
records a 440Hz tone instead, to check the Record page without one.

## Workshop Cardputer

Joining "This computer" on the Network page puts the board online through the computer's
connection, and from there it works as on the board: updating the catalogue and fetching
firmware go to the real servers, and land in `wscards/` on the simulated SD card.

F1 plugs a Workshop Computer into the USB port, in its boot ROM as when its boot button is
held, and F1 again unplugs it. It's the pretend Computer from the desktop tests
(`host/tests/fake_picoboot.h`), as strict as the real boot ROM. Its card holds 2MB and
keeps what's written to it in `host/out/sim/board/computer-card.bin`. After a write, the
Computer restarts into the new firmware and so leaves the bus, as a real one does.

## Keys

The Cardputer's keys are where they are on the computer's keyboard. Also:

| Computer | Cardputer |
|---|---|
| Ctrl | Fn |
| left Option | Opt |
| right Option | Alt |
| Esc | `` ` `` (back) |
| arrows | Fn + `;` `.` `,` `/` |
| Backspace | Del |
| Return | Enter |
| F1 | plugs a Workshop Computer in or out |
| Mouse drag | tilts the board, for the motion sources |
| F2 | shakes the board |
| F3 | puts the board back level |

Cmd is left to the computer, so Cmd+Q quits. Keys don't repeat, as on the board.

## Options

    --sd DIR      the SD card's folder
    --no-sd       start with no card in
    --flash DIR   the board's flash
    --scale N     the window, N times 240x135 (default 4)
    --no-mic      don't open the microphone
    --computer    start with a Workshop Computer plugged in
    --mute        no sound
    --record WAV  saves everything the firmware plays, before the volume setting
    --hidden      no window
    --script S    plays keys and quits (below)

## Scripts

`--script` plays keys into the firmware, for checking a change without a person at the
keyboard. Words are as in `host/tools/key_script.h` (`tab`, `enter`, `fn+2`, `binc`, a
single character for itself), plus `@MS` to wait, `shot=PATH` to save the screen as a
PNG and `plug` to plug the Computer in or out. A mode change restarts the firmware, and
`|` starts the script's part for the next start. For example, switching to the Sequencer, entering two steps and playing them:

    ./build/sim_baymud --hidden --mute --record out/seq.wav --script \
      "@3500 space fn+\` down enter y | @4000 space fn+2 enter right right right right enter space @2000 shot=out/steps.png"

The first `@3500` waits out the start-up animation, and `space` dismisses the splash when
it waits for a key.
