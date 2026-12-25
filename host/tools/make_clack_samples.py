#!/usr/bin/env python3
"""Makes Clackputer's built-in samples from Josh Comeau's button-sounds (MIT licence).

    python3 -I tools/make_clack_samples.py             # from host/
    python3 -I tools/make_clack_samples.py --report    # and each sound's pitch and length

Writes firmware/components/clack/assets/samples.bin, which the firmware embeds. The WAVs
come from https://github.com/joshwcomeau/button-sounds at the commit below, about 135MB,
and are kept in host/build/button-sounds. Needs numpy and scipy.

Each recording holds 4 to 8 takes of a press and of its release, at the same places in
every file: take n's press starts at n seconds and its release 200ms later. Each take is
averaged to mono, trimmed, brought to 32kHz and faded at its ends. A sound's takes are all
turned up by the same amount, so a soft release stays softer than its press.

The file, little-endian:

    "CLAK", u16 version, u16 sounds, u16 takes, u16 0, u32 bytes in the file
    a sound:  char name[18], u16 first take, u8 presses, u8 releases, u16 0
    a take:   u32 offset in the file, u32 frames
    frames:   16-bit mono at 32kHz

A sound's presses come first, then its releases, in the same order.
"""
import argparse
import concurrent.futures
import os
import struct
import subprocess
import sys

import numpy as np
from scipy.signal import resample_poly

COMMIT = "0bd72bd34e58ad6a7f2c1d4f2e42102b6bc62802"
BASE = "https://raw.githubusercontent.com/joshwcomeau/button-sounds/%s/package/audio/" % COMMIT

HOST = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = os.path.join(HOST, "build", "button-sounds")
OUT = os.path.join(HOST, "..", "firmware", "components", "clack", "assets", "samples.bin")

# How many takes each sound has, from package/src/core/sprite-data.ts. The firmware's kits
# (components/clack/src/kits.cpp) name sounds by their place here, so add to the end.
SOUNDS = [
    ("asus-kbd-hard", 5), ("asus-kbd-medium", 6), ("asus-kbd-soft", 8), ("asus-kbd-space", 6),
    ("asus-mouse", 7), ("camera-latch", 5), ("carson-microflip", 5), ("ergo-mx", 6),
    ("guitar-toggle-off", 6), ("guitar-toggle-on", 6), ("halo-hard", 6), ("halo-shift", 7),
    ("halo-soft", 6), ("halo-space", 7), ("heated-blanket", 7), ("hi75-hard", 6),
    ("hi75-knob", 8), ("hi75-medium", 8), ("hi75-soft", 7), ("hi75-space", 6), ("iidx", 4),
    ("kvm-switch", 5), ("led-blacklight", 4), ("lock-closed", 5), ("lock-open", 6),
    ("low-thumps", 6), ("mx-master-3", 4), ("popper-dice", 5), ("popper-empty", 5),
    ("ps5-clicky", 7), ("ps5-double", 8), ("ps5-dull", 7), ("ps5-paddle", 6),
    ("ps5-snappy", 8), ("raddy-high", 6), ("raddy-low", 5), ("raddy-medium", 6),
    ("rival-3", 7), ("rival-3-middle", 6), ("sd-clicky", 4), ("sd-distorted", 5),
    ("sd-metallic", 7), ("sd-resonant", 6), ("sd-squelchy", 6), ("sd-standard", 7),
    ("synth-off", 8), ("synth-on", 8), ("tonal-off", 4), ("tonal-on", 4),
    ("treadmill-flinty", 4), ("treadmill-pitched", 4), ("treadmill-sharp", 4),
    ("uhk-medium", 7), ("uhk-soft", 6), ("uhk-space", 4),
]

RATE = 32000
MAX_BYTES = 3 * 1024 * 1024
PRESS_SECONDS = 0.19
RELEASE_SECONDS = 0.79
PEAK = 0.89            # -1dB
MAX_GAIN = 10.0        # so a very quiet recording's noise isn't brought up with it
ONSET = 0.04           # a take starts where it first passes this much of its own peak
TAIL = 0.002           # and ends where it last does this much of the sound's: -54dB
NAME_BYTES = 18


def fetch(name):
    path = os.path.join(CACHE, name + ".wav")
    if not os.path.exists(path):
        subprocess.run(["curl", "-sfL", "--retry", "3", "-o", path + ".part",
                        BASE + name + ".wav"], check=True)
        os.replace(path + ".part", path)
    return path


def read_wav(path):
    """(rate, mono samples in -1..1)."""
    with open(path, "rb") as fp:
        data = fp.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise SystemExit("%s isn't a WAV" % path)
    at, fmt, body = 12, None, None
    while at + 8 <= len(data):
        tag, size = data[at:at + 4], struct.unpack("<I", data[at + 4:at + 8])[0]
        if tag == b"fmt ":
            fmt = data[at + 8:at + 8 + size]
        elif tag == b"data":
            body = data[at + 8:at + 8 + size]
        at += 8 + size + (size & 1)
    kind, channels, rate, _, _, bits = struct.unpack("<HHIIHH", fmt[:16])
    if kind == 0xFFFE:
        kind = struct.unpack("<H", fmt[24:26])[0]
    if (kind, bits) == (1, 16):
        x = np.frombuffer(body[:len(body) // 2 * 2], "<i2") / 32768.0
    elif (kind, bits) == (3, 32):
        x = np.frombuffer(body[:len(body) // 4 * 4], "<f4").astype(np.float64)
    else:
        raise SystemExit("%s: format %d at %d bits" % (path, kind, bits))
    return rate, x[:len(x) // channels * channels].reshape(-1, channels).mean(axis=1)


def trim(x, floor):
    """From just before the take's onset to where it last rises over `floor`."""
    size = np.abs(x)
    start = int(np.argmax(size > size.max() * ONSET))
    start = max(0, start - RATE // 2000)
    loud = np.nonzero(size > floor)[0]
    end = min(len(x), (int(loud[-1]) if len(loud) else start) + RATE // 500)
    x = x[start:max(end, start + 64)].copy()
    fade_in, fade_out = 12, min(len(x) // 3, RATE // 200)
    x[:fade_in] *= np.linspace(0.0, 1.0, fade_in, endpoint=False)
    x[-fade_out:] *= 0.5 + 0.5 * np.cos(np.linspace(0.0, np.pi, fade_out))
    return x


def takes_of(name, count):
    rate, x = read_wav(fetch(name))
    # Rumble and offset under anything these sounds have, which would click at the trims.
    x = x - np.mean(x)
    presses, releases = [], []
    for n in range(1, count + 1):
        for into, at, seconds in ((presses, n, PRESS_SECONDS), (releases, n + 0.2, RELEASE_SECONDS)):
            cut = x[int(at * rate):int((at + seconds) * rate)]
            divisor = np.gcd(RATE, rate)
            into.append(resample_poly(cut, RATE // divisor, rate // divisor))
    peak = max(np.abs(t).max() for t in presses + releases)
    gain = min(PEAK / peak, MAX_GAIN)
    return [[trim(t * gain, peak * gain * TAIL) for t in side] for side in (presses, releases)]


def describe(takes):
    """Mean length in ms, spectral centroid in Hz, and how much of it is under 400Hz."""
    out = []
    for t in takes:
        power = np.abs(np.fft.rfft(t, 32768)) ** 2
        hz = np.fft.rfftfreq(32768, 1 / RATE)
        out.append((len(t) * 1000 / RATE, (power * hz).sum() / power.sum(),
                    power[hz < 400].sum() / power.sum(), 20 * np.log10(np.abs(t).max())))
    return np.mean(out, axis=0)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    os.makedirs(CACHE, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        list(pool.map(fetch, [name for name, _ in SOUNDS]))

    sounds, takes = [], []
    for name, count in SOUNDS:
        presses, releases = takes_of(name, count)
        encoded = name.encode()
        if len(encoded) >= NAME_BYTES:
            raise SystemExit("%s: the name is too long" % name)
        sounds.append(struct.pack("<18sHBBH", encoded, len(takes), count, count, 0))
        takes += presses + releases
        if args.report:
            p, r = describe(presses), describe(releases)
            print("%-18s x%d  press %4.0fms %5.0fHz low %3.0f%% %4.0fdB   release %4.0fms %5.0fHz low %3.0f%% %4.0fdB"
                  % (name, count, p[0], p[1], p[2] * 100, p[3], r[0], r[1], r[2] * 100, r[3]))

    at = 16 + 24 * len(sounds) + 8 * len(takes)
    index, body = [], []
    for t in takes:
        frames = np.clip(np.round(t * 32767), -32768, 32767).astype("<i2").tobytes()
        index.append(struct.pack("<II", at, len(t)))
        body.append(frames)
        at += len(frames)
    if at > MAX_BYTES:
        raise SystemExit("%.2fMB is over the %dMB the firmware leaves" % (at / 1048576, MAX_BYTES >> 20))
    data = b"".join([struct.pack("<4sHHHHI", b"CLAK", 1, len(sounds), len(takes), 0, at)]
                    + sounds + index + body)
    assert len(data) == at
    with open(OUT, "wb") as fp:
        fp.write(data)
    seconds = sum(len(t) for t in takes) / RATE
    print("%d sounds, %d takes, %.1f seconds, %.2fMB" % (len(sounds), len(takes), seconds, at / 1048576))


if __name__ == "__main__":
    sys.exit(main())
