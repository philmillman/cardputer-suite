MIDI device presets for LFO mode

Copy this whole folder to the SD card as /midi. In LFO mode:
  - the Edit page's Device row lists every chart in devices/, and Enter on the CC row picks
    a CC from the device's chart by section;
  - l on the Slots page loads a ready-made setup from setups/ into the selected slot and
    the ones after it.

devices/ holds CC charts in the pencilresearch/midi CSV format. Any chart from
https://github.com/pencilresearch/midi can be copied in as it is, up to 32 of them.
setups/ holds a text file per device, with the same name as its chart. docs/ui.md in the
firmware repo describes both, and which CCs are never sent.

The SD card page at https://cardputer.philmill.dev/sd/ copies these, and any other
pencilresearch chart, to a card in a card reader.

Run host/tools/fetch_devices.py to download the pencilresearch charts again. Licence and
sources: LICENSE.txt.
