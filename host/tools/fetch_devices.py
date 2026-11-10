#!/usr/bin/env python3
"""Downloads the device CC charts in midi/devices from pencilresearch/midi.

The charts are CC-BY-SA-4.0, so they're copied unchanged and credited in
midi/LICENSE.txt. The commit is pinned, so a run gives the same files until it's moved
on. Run from host/:

    python3 tools/fetch_devices.py

The hand-written charts (Bad Mood, Brothers '82, Woovebox, Pluto) aren't touched.
"""
import pathlib
import urllib.parse
import urllib.request

COMMIT = "215c64e8d3b33e0b248f62f75531b409a002ea2f"  # 2026-11-08
BASE = f"https://raw.githubusercontent.com/pencilresearch/midi/{COMMIT}/"

# (path in pencilresearch, file name on the card). Card names are plain ASCII.
DEVICES = [
    ("Hologram/Microcosm.csv", "Hologram Microcosm.csv"),
    ("Chase Bliss/Onward.csv", "Chase Bliss Onward.csv"),
    ("Chase Bliss/Lost and Found.csv", "Chase Bliss Lost and Found.csv"),
    ("Chase Bliss/Brothers.csv", "Chase Bliss Brothers.csv"),
    ("Synthstrom/Deluge.csv", "Synthstrom Deluge.csv"),
    ("Novation/Circuit Rhythm.csv", "Novation Circuit Rhythm.csv"),
    ("Fred's Lab/Tooro.csv", "Fred's Lab Tooro.csv"),
    ("Arturia/MicroFreak.csv", "Arturia MicroFreak.csv"),
    ("Yamaha/reface CP.csv", "Yamaha reface CP.csv"),
    ("Waldorf/Streichfett.csv", "Waldorf Streichfett.csv"),
    ("Dreadbox/Nymphes.csv", "Dreadbox Nymphes.csv"),
    ("Studiologic/Sledge.csv", "Studiologic Sledge.csv"),
    ("KORG/volca keys.csv", "KORG volca keys.csv"),
]


def main():
    out = pathlib.Path(__file__).resolve().parent.parent.parent / "midi" / "devices"
    out.mkdir(parents=True, exist_ok=True)
    for source, name in DEVICES:
        url = BASE + urllib.parse.quote(source)
        with urllib.request.urlopen(url) as response:
            data = response.read()
        (out / name).write_bytes(data)
        print(f"{name}: {len(data)} bytes")


if __name__ == "__main__":
    main()
